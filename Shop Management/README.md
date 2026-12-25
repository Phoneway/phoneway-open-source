# Phoneway Shop Management 1.1.0

PHONEWAY TECHNICAL INSTITUTE

Native offline Windows x64 development build. Runs on Windows 10 x64, Windows 11 x64, and later Windows. The portable executable uses Windows system DLLs and a statically linked C++ runtime. No installation or network connection is required. Open `PhonewayShopManagement.exe`.

Shop records are stored in `%LOCALAPPDATA%\Phoneway\ShopManagement\shop.json`. The `PHONEWAY_SHOP_FILE` environment variable selects a separate file for isolated test sessions.

## What it does

- Dashboard for today’s sales, this month’s sales, open repairs, outstanding balances and low stock
- Customers, inventory, stock adjustments and reorder status
- Sales with quantity, discount, tax from settings, payment and void
- Repair cases with customer or repair shop, brand, model, IMEI, appearance, issue, diagnosis, amount and delivery date
- Save, Save & Alert, and Save, Alert & Print for a repair case
- Repair jobs with status, parts, labour, payments, due today and overdue counts
- Date-range sales report
- Search box and Search button that show entries matching a customer name, mobile number or any other typed text
- Settings, sample shop, JSON backup export and import

Use the left buttons to change view. Select a row before paying, voiding, advancing a repair, adding a part or recording a job payment. Export a backup before clearing shop data.

This local build is unsigned. It is a development verification release, not a public signed release.

## Build

From a Visual Studio x64 developer prompt:

```powershell
powershell -File .\build.ps1
```
