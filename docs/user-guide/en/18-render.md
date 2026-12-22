<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# 18. Render

The **Render** tab makes a realistic picture of the project (light, shadows, reflections) for the customer. It only
shows the model; it never changes it. The picture is made on the processor and gets cleaner the longer it runs.

## Making a picture

1. Set the **3D view** the way the picture should look (the render uses the current camera of the 3D view).
2. Open the **Render** tab, choose the settings below and press **Start**. The picture appears at once, rough and
   grainy, and improves as samples are added.
3. The status shows "N samples per pixel, T s". Press **Stop** to finish early, or wait for the sample limit.
4. Press **Save image…** and choose **PNG** or **JPEG**.

## Settings

* **Resolution**: **Preview (640 × 360)**, **1280 × 720 (HD)**, **1920 × 1080 (Full HD)** (default) or
  **3840 × 2160 (4K)**.
* **Light**: **Day** (sky and sun, shadows through windows), **Evening** (warm light, lights under wall cabinets),
  **Studio** (soft boxes, even light).
* **Samples**: **64**, **256** (default), **1024** or **Until stopped**. More samples mean less grain and more time.
* **Exposure**: slider from −4.0 to +4.0 EV; brightens or darkens the picture.
* **Denoise (edge-aware filter)**: smooths the grain but keeps the edges. Handy for quick checks; turn it off to see
  the raw result.

Exposure and denoise change the picture immediately. Changing **Resolution** or **Light** while rendering restarts it.

## Material appearance

The table lists every material of the project library. It sets only the look in the render, not the material itself.

* **Finish**: matte, melamine, gloss lacquer, oiled wood, glass, brushed or polished metal.
* **Texture**: plain, wood grain, stone, marble, concrete, brick, tiles.
* **Colour** (click to pick) and **Roughness** (0 = mirror-like, 1 = fully matt).
* **Auto** means "chosen from the material name and colour". **Reset** returns the row to Auto.

These settings are **saved in the project** and each change is an undo step.

## Your own decor pictures

A material can be shown with a photo or scan of its decor (JPG, PNG or BMP), for example an oak board.

1. In the material table press **Texture image…** in the row of the material.
2. **Picture file**: type the path or press **Browse…**.
3. **Real width of the picture**: how many millimetres the picture covers from its left to its right edge. This sets
   the scale. **Auto** takes the shorter side of the picture as the sheet width of the material (for example 2070 mm)
   and works out the other side from the picture's proportions. The height always follows the proportions.
4. **Mirror every other repeat** hides the seams of a picture that does not tile. **Turn the picture by 90°** turns
   it when the grain ends up across the part.

The **longer side of the picture is laid along the grain** of each part (a square picture: left to right), on both
faces. Parts without a grain direction lay it along their length. The picture repeats over larger parts, and every
part starts at the same corner of the picture. Edge bands of the same colour as the material show the picture too;
other bands and raw edges keep their own colour.

The button then shows the file name; press it to change the settings or to **Remove picture**. Choosing and removing
are undo steps. The picture is stored with the material in the project: a file inside the project file's folder is
remembered **relative** to it (move the folder as a whole), a file elsewhere by its full path. Only the path is
stored, not the picture itself, so send the picture files along with the project.

If a file is missing or cannot be read, the material is rendered as before and a note under the settings names the
file. A project that was never saved cannot find relative names: save it first. Network addresses are not read;
copy the picture next to the project. Pictures over 100 MB or 64 megapixels are refused; pictures larger than
4096 pixels on a side are scaled down.

While a picture is used, **Colour** is inactive. Choosing another **Texture** overrides the picture; **Auto
(Picture)** brings it back.

## When you edit the model

Any change to the project (cabinet, room, material look) stops the picture, because it no longer matches. If the
render was running, it restarts at once with the change. If it had finished, the status says "The project changed:
press Start to render it again."

## Tips

* The picture is rough at first and gets cleaner the longer it runs. In a test on a 4-core processor the sample
  kitchen at HD was recognisable after about 5 seconds and clean after about a minute; a faster processor is
  quicker, Full HD and 4K are slower. Try **Preview** or **HD** first, then raise the quality.
* Light from windows converges slowly: for interiors with windows use more samples, or the **Studio** preset.
* To look into the room from outside, rotate the 3D view: walls are seen only from the room side.
* Texture names such as parquet or brick in the room finish also choose a texture.

## Limits

* The built-in textures (wood, stone and so on) are generated patterns. Your own pictures are used for **board
  materials only** (not for room surfaces or profiles), as flat colour: no relief or gloss maps.
* **Profile parts** take their colour from the section; aluminium or steel sections look metallic, oak or pine
  ones get a wood texture (guessed from the section's name, material and finish).
* **Holes and grooves are not modelled** (drilling, cut-outs of operations are not visible).
* Of the hardware only **bar handles** are drawn.
