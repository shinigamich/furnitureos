fos_add_module(domain SOURCES src/part.cpp src/bend.cpp src/model.cpp src/profile.cpp src/fixtures.cpp DEPS fos::core fos::geometry)
fos_add_tests(domain SOURCES tests/domain_tests.cpp tests/profile_tests.cpp tests/bend_tests.cpp tests/premill_tests.cpp)
