// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/session.hpp"

#include "fos/app/autosave.hpp"
#include "fos/app/generated_text.hpp"
#include "fos/app/project_name.hpp"

#include <QCoreApplication>
#include <QDateTime>
#include <QUuid>

#include <algorithm>
#include <limits>

namespace fos::app {

namespace fs = std::filesystem;

namespace {

project::Metadata freshMetadata(std::string name) {
    project::Metadata m;
    m.id = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
    m.name = std::move(name);
    m.createdAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString();
    m.modifiedAt = m.createdAt;
    return m;
}

core::Error notOpen() {
    return core::makeError(core::ErrorCode::InvalidArgument,
                           "The project has not been saved yet; choose a file name with Save As.");
}

} // namespace

Session::Session(QObject* parent) : QObject(parent) {
    document_ = std::make_unique<project::Document>(project::newProject(freshMetadata(freshProjectName())));
    attachObserver();
    refresh();
}

Session::~Session() = default;

void Session::attachObserver() {
    document_->addObserver([this](const project::ChangeNotice&) {
        ++revision_;
        refresh();
        pruneSelection();
        emit projectChanged();
        emit savedStateChanged();
    });
}

void Session::refresh() {
    production_.reset();
    cutting_.reset();
    validation_.reset();
    auto r = document_->resolve();
    if (r) {
        resolved_ = std::move(r).value();
        localizeNames(*resolved_);
        resolveError_.clear();
    } else {
        resolved_.reset();
        resolveError_ = r.error().message;
    }
}

void Session::replaceDocument(project::Project project, fs::path path) {
    document_ = std::make_unique<project::Document>(std::move(project));
    attachObserver();
    path_ = std::move(path);
    forcedDirty_ = false;
    ++revision_;
    autosavedRevision_.reset();
    selection_ = {};
    refresh();
    emit documentReplaced();
    emit projectChanged();
    emit selectionChanged();
    emit savedStateChanged();
}

std::string Session::freshProjectName() const {
    // An untouched new project (the empty "Project 1" at start-up) keeps its name when it is
    // replaced by another new project or a template; otherwise the next number.
    if (document_ && path_.empty() && !isDirty() && project().items.empty() &&
        isAutomaticProjectName(QString::fromStdString(project().metadata.name)))
        return project().metadata.name;
    return numberedProjectName(nextProjectNumber()).toStdString();
}

void Session::newProject() { replaceDocument(project::newProject(freshMetadata(freshProjectName())), {}); }

core::Result<void> Session::newFromTemplate(TemplateKind kind, const std::optional<TemplateSize>& size) {
    project::Project p = project::newProject(freshMetadata(freshProjectName()));
    auto item = makeTemplateItem(kind, nextItemId(p), templateTitle(kind).toStdString(), p.libraries, size);
    if (!item) return item.error();
    addRequiredGenericHardware(p.libraries, item.value()); // a table's generic leg
    p.items.push_back(std::move(item).value());
    const std::string id = p.items.back().id();
    replaceDocument(std::move(p), {});
    selectItem(id);
    return {};
}

double Session::rightEdge() const {
    double edge = 0;
    bool any = false;
    if (resolved_)
        for (const auto& a : resolved_->model.assemblies) {
            const auto box = a.bounds().transformed(a.placement);
            if (box.empty()) continue;
            edge = any ? std::max(edge, box.max.x) : box.max.x;
            any = true;
        }
    return edge;
}

core::Result<std::string> Session::addFromTemplate(TemplateKind kind, const std::optional<TemplateSize>& size) {
    const auto& p = project();
    const std::string id = nextItemId(p);
    auto item = makeTemplateItem(kind, id, uniqueItemName(p, templateTitle(kind).toStdString()), p.libraries, size);
    if (!item) return item.error();
    item.value().cabinet()->placement = geometry::Transform::translation({rightEdge(), 0, 0});
    if (auto r = execute(project::commands::addItem(std::move(item).value())); !r) return r.error();
    selectItem(id);
    return id;
}

core::Result<core::Diagnostics> Session::open(const fs::path& path, const formats::LoadOptions& options) {
    auto loaded = project::loadProject(path, options);
    if (!loaded) return loaded.error();
    core::Diagnostics diagnostics = loaded.value().diagnostics;
    replaceDocument(std::move(loaded.value().project), path);
    return diagnostics;
}

core::Result<core::Diagnostics> Session::openUntitledCopy(std::string_view text, std::string_view sourceName) {
    auto loaded = project::parseProject(text, {}, sourceName);
    if (!loaded) return loaded.error();
    core::Diagnostics diagnostics = loaded.value().diagnostics;
    project::Project p = std::move(loaded.value().project);
    // A copy, not the original: its own id (recovery key) and dates; name and libraries kept.
    const project::Metadata fresh = freshMetadata({});
    p.metadata.id = fresh.id;
    p.metadata.createdAt = fresh.createdAt;
    p.metadata.modifiedAt = fresh.modifiedAt;
    replaceDocument(std::move(p), {});
    return diagnostics;
}

core::Result<core::Diagnostics> Session::openRecovered(const fs::path& path) {
    auto recovered = project::recoverProject(path);
    if (!recovered) return recovered.error();
    core::Diagnostics diagnostics = recovered.value().diagnostics;
    auto onDisk = project::loadProject(path);
    if (onDisk) {
        // The recovered state replaces the file's state as one undoable step.
        replaceDocument(std::move(onDisk.value().project), path);
        project::Project state = std::move(recovered.value().project);
        project::Command cmd;
        cmd.label = {"Recover {0} from autosave or backup", {path.filename().string()}};
        cmd.apply = [state](project::Project& p) -> core::Result<project::Affected> {
            p = state;
            project::Affected a;
            for (const auto& item : p.items) a.items.push_back(item.id());
            a.libraries = true;
            a.settings = true;
            return a;
        };
        if (auto r = document_->execute(cmd); !r) return r.error();
    } else {
        replaceDocument(std::move(recovered.value().project), path);
        forcedDirty_ = true;
        emit savedStateChanged();
    }
    return diagnostics;
}

core::Result<core::Diagnostics> Session::restoreRecovery(const RecoveryEntry& entry) {
    auto loaded = project::loadProject(entry.file);
    if (!loaded) return loaded.error();
    core::Diagnostics diagnostics = loaded.value().diagnostics;
    const fs::path original = entry.originalPath.isEmpty() ? fs::path() : fs::path(entry.originalPath.toStdU16String());
    replaceDocument(std::move(loaded.value().project), original);
    forcedDirty_ = true;
    emit savedStateChanged();
    if (entry.key != recoveryKey()) {
        // Keep the recovered state safe under the key later autosaves use, then drop the old copy.
        if (auto r = autosave(); !r) return r.error();
        (void)recoveryStore().remove(entry.key);
    }
    return diagnostics;
}

core::Result<void> Session::save() {
    if (path_.empty()) return notOpen();
    return saveAs(path_);
}

core::Result<void> Session::saveAs(const fs::path& path) {
    const std::string oldKey = recoveryKey();
    auto r = document_->save(path);
    if (!r) return r.error();
    path_ = path;
    forcedDirty_ = false;
    const RecoveryStore store = recoveryStore();
    (void)store.remove(oldKey);
    (void)store.remove(recoveryKey());
    (void)formats::discardAutosave(path); // legacy "<file>.autosave" of earlier versions
    emit savedStateChanged();
    return {};
}

std::string Session::recoveryKey() const {
    return path_.empty() ? untitledRecoveryKey(project().metadata.id) : app::recoveryKey(path_);
}

fs::path Session::autosaveTarget() const { return recoveryStore().fileFor(recoveryKey()); }

void Session::setRecoveryDirectory(fs::path directory) { recoveryDir_ = std::move(directory); }

RecoveryStore Session::recoveryStore() const {
    std::error_code ec;
    return RecoveryStore(recoveryDir_.empty() ? fs::temp_directory_path(ec) / "furnitureos-recovery" : recoveryDir_);
}

core::Result<void> Session::autosave() {
    auto r = recoveryStore().write(recoveryKey(), project(), path_);
    if (!r) return r.error();
    autosavedRevision_ = revision_;
    return {};
}

void Session::discardAutosave() { (void)recoveryStore().remove(recoveryKey()); }

core::Result<void> Session::execute(const project::Command& command, project::Merge merge) {
    if (!command.apply) return document_->execute(command, merge);
    project::Command localized = command;
    localized.apply = [this, &command](project::Project& next) {
        auto affected = command.apply(next);
        if (affected.ok()) localizeNewPanels(project(), next);
        return affected;
    };
    return document_->execute(localized, merge);
}

core::Result<void> Session::undo() { return document_->undo(); }
core::Result<void> Session::redo() { return document_->redo(); }

core::Result<void> Session::deleteItem(const std::string& itemId) {
    return execute(project::commands::removeItem(itemId));
}

core::Result<std::string> Session::duplicateItem(const std::string& itemId) {
    const project::Item* item = project().findItem(itemId);
    if (!item) return core::makeError(core::ErrorCode::NotFound, "Item '" + itemId + "' does not exist.", itemId);
    const std::string id = nextItemId(project());
    const std::string name = uniqueItemName(project(), item->name());
    // The copy keeps the original's orientation and is moved to the right of every item.
    geometry::Transform placement = item->placement();
    double shift = 0;
    if (resolved_)
        if (const auto* a = resolved_->model.findAssembly(domain::AssemblyId(itemId))) {
            const auto box = a->bounds().transformed(a->placement);
            if (!box.empty()) shift = rightEdge() - box.min.x;
        }
    placement = geometry::Transform::translation({shift, 0, 0}) * placement;
    if (auto r = execute(project::commands::duplicateItem(itemId, id, name, placement)); !r) return r.error();
    selectItem(id);
    return id;
}

bool Session::isDirty() const noexcept { return forcedDirty_ || document_->isDirty(); }

const project::ProductionReports& Session::productionReports() {
    if (!production_)
        production_ = resolved_ ? project::productionReports(*resolved_, project::productionOptions(project()))
                                : project::ProductionReports{};
    return *production_;
}

const project::CuttingPlans& Session::cuttingPlans() {
    if (!cutting_) cutting_ = resolved_ ? project::cuttingPlans(*resolved_, project().cutting) : project::CuttingPlans{};
    return *cutting_;
}

const validation::ValidationReport& Session::validationReport() {
    if (!validation_)
        validation_ = resolved_ ? validation::validateModel(resolved_->model, validationOptions()) : validation::ValidationReport{};
    return *validation_;
}

validation::ValidationOptions Session::validationOptions() const {
    validation::ValidationOptions options;
    options.checkEngineering = engineeringChecks_;
    return options;
}

void Session::setEngineeringChecks(bool on) {
    if (on == engineeringChecks_) return;
    engineeringChecks_ = on;
    validation_.reset();
    emit validationChanged();
}

std::string Session::itemOfPart(const std::string& partId) const {
    if (!resolved_) return {};
    for (const auto& a : resolved_->model.assemblies)
        if (a.findPart(domain::PartId(partId)) || a.findProfile(domain::PartId(partId))) return a.id.str();
    return {};
}

const domain::Part* Session::findPart(const std::string& partId) const {
    if (!resolved_) return nullptr;
    for (const auto& a : resolved_->model.assemblies)
        if (const auto* p = a.findPart(domain::PartId(partId))) return p;
    return nullptr;
}

void Session::setSelection(Selection s) {
    std::vector<std::string> parts;
    for (const auto& id : s.partIds) {
        const std::string owner = itemOfPart(id);
        if (owner.empty()) continue;
        if (s.itemId.empty()) s.itemId = owner;
        if (owner == s.itemId && std::find(parts.begin(), parts.end(), id) == parts.end()) parts.push_back(id);
    }
    s.partIds = std::move(parts);
    if (!s.itemId.empty() && !project().findItem(s.itemId)) {
        s.itemId.clear();
        s.partIds.clear();
    }
    std::vector<std::string> extra;
    for (const auto& id : s.extraItemIds) {
        if (!project().findItem(id) || id == s.itemId || std::find(extra.begin(), extra.end(), id) != extra.end())
            continue;
        if (s.itemId.empty()) s.itemId = id; // the first remaining item becomes the primary one
        else extra.push_back(id);
    }
    s.extraItemIds = std::move(extra);
    if (s == selection_) return;
    selection_ = std::move(s);
    emit selectionChanged();
}

void Session::selectPart(const std::string& partId) {
    if (partId.empty()) return setSelection({});
    setSelection({{}, {partId}});
}

void Session::selectItem(const std::string& itemId) { setSelection({itemId, {}}); }

void Session::selectItems(const std::vector<std::string>& itemIds) {
    Selection s;
    s.extraItemIds = itemIds; // normalised: the first existing id becomes the primary item
    setSelection(std::move(s));
}

void Session::toggleItemSelected(const std::string& itemId) {
    if (!project().findItem(itemId)) return;
    auto items = selection_.allItems();
    const auto it = std::find(items.begin(), items.end(), itemId);
    if (it != items.end()) items.erase(it);
    else items.push_back(itemId);
    selectItems(items);
}

std::vector<std::string> Selection::allItems() const {
    std::vector<std::string> out;
    if (!itemId.empty()) out.push_back(itemId);
    for (const auto& id : extraItemIds)
        if (id != itemId && std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
    return out;
}

void Session::pruneSelection() { setSelection(selection_); }

} // namespace fos::app
