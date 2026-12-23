<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# 9. Quotes

The **Quote** tab (or **Project ▸ Quote**) is a customer price estimate calculated only from the **library prices**
and the **pricing settings**. Nothing is estimated: an item without a price is shown as **UNPRICED** and is not
included in the total.

## Before the first quote

1. Enter prices in **Project ▸ Libraries…** ([chapter 4](04-materials-and-libraries.md)):
   materials (**Cost per m²** and/or **Cost per sheet**), edge bands (**Cost per metre**), hardware (**Unit cost**).
   Glass panes are priced by the glass material's cost per m².
2. Open **Project ▸ Pricing settings…** and set:
   * **Waste** (% added to the cut area of boards priced by area),
   * **Markup** (% on the subtotal) and **Tax** (% on subtotal + markup),
   * labour rates: **Labour per part**, **Labour per drilled hole**, **Labour per edge banding metre**, **Labour per
     cut metre**,
   * **Currency** (a label only, no conversion).

## Reading the quote

Lines are grouped: materials, edge banding, hardware, bought-in items, labour, then subtotal, markup, tax and
**TOTAL**.

* **Use cutting plan sheets** off: boards are priced by cut area + waste.
* **Use cutting plan sheets** on: boards are priced per sheet from the (heuristic) cutting plans; the cut length of
  the plans feeds "labour per cut metre" (without plans that labour line is unpriced).

**Detailed quote ▸ Export CSV…** saves the quote for a spreadsheet or your own quote template.

## Own lines, discount and purchase units

* **Own lines** (tab under the quote): delivery, installation, lighting, a bought sink. Each has a name, quantity, unit
  and price, and says whether the markup applies to it. **Add…**, **Change…**, **Delete**, **Move up / down**; every
  change can be undone. A line without a price is **UNPRICED**.
* **Pricing settings ▸ General**: **Discount** (percent or a fixed amount, taken after the markup and before tax; an
  amount larger than that is refused), **Round the total** (to the nearest 1, 10 or 100, shown as its own line),
  **Charge boards by area as whole sheets**.
* **Pricing settings ▸ Materials and edge bands**: waste for a single material (instead of the general one) and the
  roll length of an edge band (the need is then rounded up to whole rolls; the note shows the exact need).

## Quote for the customer

Fill in the **Customer quote** tab under the quote (name, phone, address, quote number, date, valid until), then **Print…**,
**Save as PDF…** or **Save as HTML…**. It lists the furniture (groups and single items), your own lines without
prices, and the discount, tax, rounding and total: no purchase prices, markup or notes. If something is unpriced you
are asked first and the document is marked as preliminary. **Customer data is saved in the project file** - keep that
in mind before sending the file to someone.

**Detailed quote** (top right) prints or saves the full table with all prices (PDF, HTML, CSV) - for your own use.

## Limits

Check every quote before sending it. A batch quote of several projects is available from the command line only
(`fos batch quote`); it does not apply own lines, discount, waste per material, whole sheets, rolls or rounding.
