#include "shop_engine.h"

#include <filesystem>
#include <iostream>

using namespace shop;

static int failures = 0;

static void check(bool ok, const char *name) {
  std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
  if (!ok)
    ++failures;
}

int main() {
  try {
    check(parseMoney(L"12.50") == 1250, "parse money");
    bool bad = false;
    try {
      parseMoney(L"12.555");
    } catch (const Error &) {
      bad = true;
    }
    check(bad, "reject extra decimals");

    Line two{L"", L"", L"", 2, 5000, 0};
    const auto totals = invoiceTotals({two}, 1000, 18);
    check(totals.total == 10620, "invoice tax total");

    Shop data;
    data.settings.taxRate = 18;
    Customer customer;
    customer.name = L"Asha Verma";
    customer.phone = L"9000000001";
    const auto customerId = addCustomer(data, customer).id;
    Product battery;
    battery.sku = L"bat-a15";
    battery.name = L"A15 battery";
    battery.cost = parseMoney(L"650");
    battery.price = parseMoney(L"999");
    battery.reorder = 2;
    const auto batteryId = addProduct(data, battery, 4).id;
    Line sale;
    sale.productId = batteryId;
    sale.qty = 1;
    auto &invoice = recordSale(data, customerId, {sale}, 0, parseMoney(L"500"), L"UPI", L"");
    check(invoice.number == L"INV-0001", "invoice number");
    check(invoice.total == 117882, "sale total with tax");
    check(invoice.status == L"Partial", "partial payment");
    check(findProduct(data, batteryId)->stock == 3, "sale reduces stock");
    addInvoicePayment(data, invoice.id, parseMoney(L"678.82"), L"Cash");
    check(findInvoice(data, invoice.id)->status == L"Paid", "invoice paid");
    bool oversold = false;
    try {
      Line tooMany;
      tooMany.productId = batteryId;
      tooMany.qty = 9;
      recordSale(data, L"", {tooMany}, 0, 0, L"Cash", L"");
    } catch (const Error &) {
      oversold = true;
    }
    check(oversold, "reject oversell");

    Product screen;
    screen.sku = L"SCR-A15";
    screen.name = L"A15 display";
    screen.price = parseMoney(L"2499");
    screen.reorder = 1;
    const auto screenId = addProduct(data, screen, 2).id;
    Job job;
    job.customerId = customerId;
    job.brand = L"Samsung";
    job.model = L"Galaxy A15";
    job.issue = L"Display";
    job.appearance = L"Cracked screen";
    job.diagnosis = L"Touch is not responding.";
    job.delivery = today();
    job.serial = L"356789012345678";
    job.snapped = true;
    job.estimate = parseMoney(L"3200");
    const auto jobId = createJob(data, job).id;
    check(findJob(data, jobId)->device == L"Samsung Galaxy A15", "repair device from brand and model");
    check(findJob(data, jobId)->total == parseMoney(L"3200"), "new job keeps the estimate");
    addJobPart(data, jobId, screenId, 1);
    setJobLabour(data, jobId, parseMoney(L"700"));
    check(findJob(data, jobId)->total == 319900, "job total");
    check(findProduct(data, screenId)->stock == 1, "repair uses stock");
    setJobStatus(data, jobId, L"Diagnosing");
    check(findJob(data, jobId)->status == L"Diagnosing", "job status");
    const auto stats = dashboard(data, findInvoice(data, invoice.id)->date);
    check(stats.salesToday == 117882, "dashboard sales");
    check(stats.openJobs == 1, "dashboard open jobs");
    voidSale(data, invoice.id);
    check(findProduct(data, batteryId)->stock == 4, "void restores stock");

    const auto path = std::filesystem::temp_directory_path() / "phoneway-shop-test.json";
    saveShop(path, data);
    const Shop loaded = loadShop(path);
    check(loaded.customers.size() == 1 && loaded.products.size() == 2 && loaded.invoices.size() == 1, "save and load");
    check(loaded.jobs.size() == 1 && loaded.jobs.front().brand == L"Samsung" && loaded.jobs.front().snapped &&
              loaded.jobs.front().delivery == today(),
          "repair case fields survive save");
    check(sampleShop().jobs.size() == 1, "sample shop");
    std::filesystem::remove(path);
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  return failures ? 1 : 0;
}
