#include "shop_engine.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <cwctype>
#include <fstream>
#include <sstream>

namespace shop {
namespace {

std::wstring trim(std::wstring text) {
  while (!text.empty() && iswspace(text.front()))
    text.erase(text.begin());
  while (!text.empty() && iswspace(text.back()))
    text.pop_back();
  return text;
}

std::wstring requireText(std::wstring text, const char *label, size_t max) {
  text = trim(std::move(text));
  if (text.empty())
    throw Error(std::string(label) + " is required.");
  if (text.size() > max)
    text.resize(max);
  return text;
}

std::wstring clip(std::wstring text, size_t max) {
  text = trim(std::move(text));
  if (text.size() > max)
    text.resize(max);
  return text;
}

std::wstring nextId(Shop &shop, const wchar_t *prefix) {
  return std::wstring(prefix) + std::to_wstring(shop.nextId++);
}

std::wstring nextNumber(int &counter, const std::wstring &prefix) {
  wchar_t buffer[32];
  swprintf(buffer, 32, L"%s-%04d", prefix.c_str(), counter++);
  return buffer;
}

Product &productById(Shop &shop, const std::wstring &id) {
  auto *product = findProduct(shop, id);
  if (!product)
    throw Error("Product was not found.");
  return *product;
}

void moveStock(Shop &shop, Product &product, int delta, const std::wstring &reason, const std::wstring &ref) {
  if (product.stock + delta < 0)
    throw Error("Not enough stock for the selected product.");
  product.stock += delta;
  Movement movement;
  movement.id = nextId(shop, L"M");
  movement.date = today();
  movement.productId = product.id;
  movement.name = product.name;
  movement.delta = delta;
  movement.reason = reason;
  movement.ref = ref;
  shop.movements.insert(shop.movements.begin(), movement);
  if (shop.movements.size() > 500)
    shop.movements.resize(500);
}

void refreshJob(Job &job) {
  std::int64_t parts = 0;
  for (const auto &part : job.parts)
    parts += static_cast<std::int64_t>(part.qty) * part.price;
  job.total = (job.parts.empty() && job.labour == 0) ? job.estimate : parts + job.labour;
}

std::string utf8(const std::wstring &text) {
  if (text.empty())
    return {};
  const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
  std::string out(static_cast<size_t>(size), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), size, nullptr, nullptr);
  return out;
}

std::wstring wide(const std::string &text) {
  if (text.empty())
    return {};
  const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring out(static_cast<size_t>(size), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), size);
  return out;
}

std::string escape(const std::wstring &text) {
  std::string out;
  for (unsigned char ch : utf8(text)) {
    if (ch == '"' || ch == '\\') {
      out.push_back('\\');
      out.push_back(static_cast<char>(ch));
    } else if (ch < 0x20) {
      char buffer[8];
      std::snprintf(buffer, sizeof(buffer), "\\u%04x", ch);
      out += buffer;
    } else {
      out.push_back(static_cast<char>(ch));
    }
  }
  return out;
}

struct Reader {
  const std::string &text;
  size_t i = 0;
  void skip() {
    while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i])))
      ++i;
  }
  char peek() {
    skip();
    if (i >= text.size())
      throw Error("Shop file ended unexpectedly.");
    return text[i];
  }
  void expect(char ch) {
    if (peek() != ch)
      throw Error("Shop file is not valid JSON.");
    ++i;
  }
  std::string string() {
    expect('"');
    std::string out;
    while (i < text.size()) {
      const char ch = text[i++];
      if (ch == '"')
        return out;
      if (ch == '\\') {
        if (i >= text.size())
          break;
        const char esc = text[i++];
        if (esc == '"' || esc == '\\' || esc == '/')
          out.push_back(esc);
        else if (esc == 'n')
          out.push_back('\n');
        else if (esc == 'u') {
          if (i + 4 > text.size())
            throw Error("Shop file has a bad escape.");
          unsigned value = 0;
          try {
            value = static_cast<unsigned>(std::stoi(text.substr(i, 4), nullptr, 16));
          } catch (const std::exception &) {
            throw Error("Shop file has a bad escape.");
          }
          i += 4;
          if (value >= 0xD800 && value <= 0xDBFF && i + 6 <= text.size() && text[i] == '\\' && text[i + 1] == 'u') {
            unsigned low = 0;
            try {
              low = static_cast<unsigned>(std::stoi(text.substr(i + 2, 4), nullptr, 16));
            } catch (const std::exception &) {
              throw Error("Shop file has a bad escape.");
            }
            if (low >= 0xDC00 && low <= 0xDFFF) {
              value = 0x10000 + ((value - 0xD800) << 10) + (low - 0xDC00);
              i += 6;
            }
          }
          wchar_t wide[2]{};
          int wideCount = 1;
          if (value <= 0xFFFF) {
            wide[0] = static_cast<wchar_t>(value);
          } else {
            value -= 0x10000;
            wide[0] = static_cast<wchar_t>(0xD800 + (value >> 10));
            wide[1] = static_cast<wchar_t>(0xDC00 + (value & 0x3FF));
            wideCount = 2;
          }
          char utf8[8]{};
          const int bytes = WideCharToMultiByte(CP_UTF8, 0, wide, wideCount, utf8, 8, nullptr, nullptr);
          if (bytes <= 0)
            throw Error("Shop file has a bad escape.");
          out.append(utf8, static_cast<size_t>(bytes));
        } else {
          throw Error("Shop file has a bad escape.");
        }
      } else {
        out.push_back(ch);
      }
    }
    throw Error("Shop file has an unfinished string.");
  }
  std::int64_t integer() {
    skip();
    const size_t start = i;
    if (i < text.size() && text[i] == '-')
      ++i;
    if (i >= text.size() || !std::isdigit(static_cast<unsigned char>(text[i])))
      throw Error("Shop file has a bad number.");
    while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])))
      ++i;
    if (i < text.size() && text[i] == '.')
      throw Error("Shop file has a bad number.");
    return std::stoll(text.substr(start, i - start));
  }
  double number() {
    skip();
    const size_t start = i;
    if (i < text.size() && (text[i] == '-' || text[i] == '+'))
      ++i;
    while (i < text.size() && (std::isdigit(static_cast<unsigned char>(text[i])) || text[i] == '.'))
      ++i;
    return std::stod(text.substr(start, i - start));
  }
  bool boolean() {
    skip();
    if (text.compare(i, 4, "true") == 0) {
      i += 4;
      return true;
    }
    if (text.compare(i, 5, "false") == 0) {
      i += 5;
      return false;
    }
    throw Error("Shop file has a bad boolean.");
  }
};

std::wstring fieldString(Reader &reader) { return wide(reader.string()); }

} // namespace

std::wstring today() {
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  localtime_s(&local, &now);
  wchar_t buffer[16];
  swprintf(buffer, 16, L"%04d-%02d-%02d", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
  return buffer;
}

std::wstring addDays(int days) {
  const std::time_t now = std::time(nullptr) + static_cast<std::time_t>(days) * 86400;
  std::tm local{};
  localtime_s(&local, &now);
  wchar_t buffer[16];
  swprintf(buffer, 16, L"%04d-%02d-%02d", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
  return buffer;
}

std::int64_t parseMoney(const std::wstring &text) {
  const std::wstring value = trim(text);
  if (value.empty())
    throw Error("Enter an amount with up to 2 decimal places.");
  const auto dot = value.find(L'.');
  const std::wstring whole = dot == std::wstring::npos ? value : value.substr(0, dot);
  std::wstring fraction = dot == std::wstring::npos ? L"" : value.substr(dot + 1);
  if (whole.empty() || fraction.size() > 2)
    throw Error("Enter an amount with up to 2 decimal places.");
  for (wchar_t ch : whole)
    if (ch < L'0' || ch > L'9')
      throw Error("Enter an amount with up to 2 decimal places.");
  for (wchar_t ch : fraction)
    if (ch < L'0' || ch > L'9')
      throw Error("Enter an amount with up to 2 decimal places.");
  while (fraction.size() < 2)
    fraction.push_back(L'0');
  const std::int64_t major = std::stoll(whole);
  const std::int64_t minor = fraction.empty() ? 0 : std::stoll(fraction);
  if (major > 9000000000000LL)
    throw Error("Amount is too large.");
  return major * 100 + minor;
}

std::wstring formatMoney(std::int64_t minor, const std::wstring &symbol) {
  const bool negative = minor < 0;
  if (negative)
    minor = -minor;
  wchar_t buffer[64];
  swprintf(buffer, 64, L"%s%s%lld.%02lld", negative ? L"-" : L"", symbol.c_str(),
           static_cast<long long>(minor / 100), static_cast<long long>(minor % 100));
  return buffer;
}

Totals invoiceTotals(const std::vector<Line> &items, std::int64_t discount, double taxRate) {
  if (items.empty())
    throw Error("Add at least one item.");
  Totals totals;
  for (const auto &item : items) {
    if (item.qty < 1)
      throw Error("Quantity must be a whole number of at least 1.");
    if (item.price < 0)
      throw Error("Item price is invalid.");
    totals.subtotal += static_cast<std::int64_t>(item.qty) * item.price;
  }
  if (discount < 0)
    throw Error("Discount is invalid.");
  if (discount > totals.subtotal)
    throw Error("Discount cannot exceed the subtotal.");
  if (taxRate < 0 || taxRate > 100)
    throw Error("Tax rate must be between 0 and 100.");
  const std::int64_t taxable = totals.subtotal - discount;
  totals.discount = discount;
  totals.tax = static_cast<std::int64_t>(std::llround(static_cast<double>(taxable) * taxRate / 100.0));
  totals.total = taxable + totals.tax;
  return totals;
}

Customer *findCustomer(Shop &shop, const std::wstring &id) {
  for (auto &customer : shop.customers)
    if (customer.id == id)
      return &customer;
  return nullptr;
}

Product *findProduct(Shop &shop, const std::wstring &id) {
  for (auto &product : shop.products)
    if (product.id == id)
      return &product;
  return nullptr;
}

Invoice *findInvoice(Shop &shop, const std::wstring &id) {
  for (auto &invoice : shop.invoices)
    if (invoice.id == id)
      return &invoice;
  return nullptr;
}

Job *findJob(Shop &shop, const std::wstring &id) {
  for (auto &job : shop.jobs)
    if (job.id == id)
      return &job;
  return nullptr;
}

Customer &addCustomer(Shop &shop, Customer input) {
  input.name = requireText(input.name, "Customer name", 80);
  input.phone = clip(input.phone, 30);
  input.email = clip(input.email, 80);
  input.address = clip(input.address, 200);
  input.notes = clip(input.notes, 400);
  input.id = nextId(shop, L"C");
  shop.customers.insert(shop.customers.begin(), input);
  return shop.customers.front();
}

void deleteCustomer(Shop &shop, const std::wstring &id) {
  for (const auto &invoice : shop.invoices)
    if (invoice.customerId == id)
      throw Error("This customer has sales or repair jobs and cannot be deleted.");
  for (const auto &job : shop.jobs)
    if (job.customerId == id)
      throw Error("This customer has sales or repair jobs and cannot be deleted.");
  shop.customers.erase(std::remove_if(shop.customers.begin(), shop.customers.end(),
                                      [&](const Customer &customer) { return customer.id == id; }),
                       shop.customers.end());
}

Product &addProduct(Shop &shop, Product input, int openingStock) {
  input.sku = requireText(input.sku, "SKU", 40);
  for (auto &ch : input.sku)
    ch = static_cast<wchar_t>(towupper(ch));
  for (const auto &product : shop.products)
    if (product.sku == input.sku)
      throw Error("That SKU is already in inventory.");
  input.name = requireText(input.name, "Product name", 80);
  input.category = clip(input.category, 40);
  if (input.category.empty())
    input.category = L"General";
  input.unit = clip(input.unit, 16);
  if (input.unit.empty())
    input.unit = L"pcs";
  if (input.price < 0 || input.cost < 0)
    throw Error("Price is invalid.");
  if (openingStock < 0 || input.reorder < 0)
    throw Error("Stock values must be zero or more.");
  input.stock = 0;
  input.id = nextId(shop, L"P");
  shop.products.insert(shop.products.begin(), input);
  if (openingStock)
    moveStock(shop, shop.products.front(), openingStock, L"Opening stock", shop.products.front().sku);
  return shop.products.front();
}

void adjustStock(Shop &shop, const std::wstring &id, int delta, const std::wstring &reason) {
  if (delta == 0)
    throw Error("Stock change must be a non-zero whole number.");
  moveStock(shop, productById(shop, id), delta, requireText(reason, "Reason", 80), productById(shop, id).sku);
}

Invoice &recordSale(Shop &shop, const std::wstring &customerId, std::vector<Line> items,
                    std::int64_t discount, std::int64_t paid, const std::wstring &method,
                    const std::wstring &note) {
  for (auto &item : items) {
    auto &product = productById(shop, item.productId);
    if (item.qty < 1)
      throw Error("Quantity must be a whole number of at least 1.");
    if (product.stock < item.qty)
      throw Error("Not enough stock for the selected product.");
    item.sku = product.sku;
    item.name = product.name;
    item.price = product.price;
    item.cost = product.cost;
  }
  const Totals totals = invoiceTotals(items, discount, shop.settings.taxRate);
  if (paid < 0 || paid > totals.total)
    throw Error("Payment cannot exceed the invoice total.");
  Invoice invoice;
  invoice.id = nextId(shop, L"I");
  invoice.number = nextNumber(shop.nextInvoice, shop.settings.invoicePrefix.empty() ? L"INV" : shop.settings.invoicePrefix);
  invoice.date = today();
  if (!customerId.empty()) {
    auto *customer = findCustomer(shop, customerId);
    if (!customer)
      throw Error("Customer was not found.");
    invoice.customerId = customer->id;
    invoice.customerName = customer->name;
    invoice.customerPhone = customer->phone;
  } else {
    invoice.customerName = L"Walk-in customer";
  }
  invoice.items = std::move(items);
  invoice.subtotal = totals.subtotal;
  invoice.discount = totals.discount;
  invoice.tax = totals.tax;
  invoice.total = totals.total;
  invoice.paid = paid;
  invoice.method = method.empty() ? L"Cash" : method;
  invoice.note = clip(note, 200);
  invoice.status = paid >= totals.total ? L"Paid" : paid > 0 ? L"Partial" : L"Unpaid";
  for (const auto &item : invoice.items)
    moveStock(shop, productById(shop, item.productId), -item.qty, L"Sale", invoice.number);
  shop.invoices.insert(shop.invoices.begin(), invoice);
  if (paid) {
    Payment payment;
    payment.id = nextId(shop, L"Y");
    payment.date = invoice.date;
    payment.customerId = invoice.customerId;
    payment.customerName = invoice.customerName;
    payment.invoiceId = invoice.id;
    payment.amount = paid;
    payment.method = invoice.method;
    payment.note = L"Sale " + invoice.number;
    shop.payments.insert(shop.payments.begin(), payment);
  }
  return shop.invoices.front();
}

void voidSale(Shop &shop, const std::wstring &id) {
  auto *invoice = findInvoice(shop, id);
  if (!invoice)
    throw Error("Invoice was not found.");
  if (invoice->voided)
    throw Error("This invoice is already void.");
  for (const auto &item : invoice->items)
    if (auto *product = findProduct(shop, item.productId))
      moveStock(shop, *product, item.qty, L"Void sale", invoice->number);
  invoice->voided = true;
  invoice->status = L"Void";
}

void addInvoicePayment(Shop &shop, const std::wstring &invoiceId, std::int64_t amount, const std::wstring &method) {
  auto *invoice = findInvoice(shop, invoiceId);
  if (!invoice)
    throw Error("Invoice was not found.");
  if (invoice->voided)
    throw Error("A void invoice cannot take a payment.");
  if (amount <= 0)
    throw Error("Payment must be greater than zero.");
  if (amount > invoice->total - invoice->paid)
    throw Error("Payment is more than the remaining balance.");
  invoice->paid += amount;
  invoice->status = invoice->paid >= invoice->total ? L"Paid" : L"Partial";
  Payment payment;
  payment.id = nextId(shop, L"Y");
  payment.date = today();
  payment.customerId = invoice->customerId;
  payment.customerName = invoice->customerName;
  payment.invoiceId = invoice->id;
  payment.amount = amount;
  payment.method = method.empty() ? L"Cash" : method;
  payment.note = L"Payment " + invoice->number;
  shop.payments.insert(shop.payments.begin(), payment);
}

Job &createJob(Shop &shop, Job input) {
  auto *customer = findCustomer(shop, input.customerId);
  if (!customer)
    throw Error("Customer was not found.");
  input.source = clip(input.source.empty() ? L"Customer" : input.source, 40);
  input.brand = clip(input.brand, 40);
  input.model = clip(input.model, 60);
  if (trim(input.device).empty())
    input.device = trim(input.brand + L" " + input.model);
  input.device = requireText(input.device, "Device", 80);
  input.issue = requireText(input.issue, "Reported issue", 300);
  input.serial = clip(input.serial, 40);
  input.accessories = clip(input.accessories, 120);
  input.appearance = clip(input.appearance, 80);
  input.suspectedPart = clip(input.suspectedPart, 80);
  input.diagnosis = clip(input.diagnosis, 400);
  input.delivery = clip(input.delivery, 20);
  input.photo = clip(input.photo, 260);
  input.lockCode = clip(input.lockCode, 40);
  input.accessories = clip(input.accessories, 120);
  if (!input.customerPhone.empty())
    customer->phone = clip(input.customerPhone, 40);
  input.notes = clip(input.notes.empty() ? input.diagnosis : input.notes, 400);
  if (input.estimate < 0)
    throw Error("Estimate is invalid.");
  input.id = nextId(shop, L"J");
  input.number = nextNumber(shop.nextJob, shop.settings.jobPrefix.empty() ? L"JOB" : shop.settings.jobPrefix);
  input.customerName = customer->name;
  input.customerPhone = customer->phone;
  input.status = L"Received";
  input.total = input.estimate;
  input.paid = 0;
  input.labour = 0;
  input.parts.clear();
  shop.jobs.insert(shop.jobs.begin(), input);
  return shop.jobs.front();
}

void addJobPart(Shop &shop, const std::wstring &jobId, const std::wstring &productId, int qty) {
  auto *job = findJob(shop, jobId);
  if (!job)
    throw Error("Repair job was not found.");
  if (job->status == L"Delivered" || job->status == L"Cancelled")
    throw Error("Parts cannot be changed on a closed job.");
  if (qty < 1)
    throw Error("Quantity must be a whole number of at least 1.");
  auto &product = productById(shop, productId);
  moveStock(shop, product, -qty, L"Repair part", job->number);
  for (auto &part : job->parts) {
    if (part.productId == product.id) {
      part.qty += qty;
      refreshJob(*job);
      return;
    }
  }
  Line part;
  part.productId = product.id;
  part.sku = product.sku;
  part.name = product.name;
  part.qty = qty;
  part.price = product.price;
  job->parts.push_back(part);
  refreshJob(*job);
}

void setJobLabour(Shop &shop, const std::wstring &jobId, std::int64_t labour) {
  auto *job = findJob(shop, jobId);
  if (!job)
    throw Error("Repair job was not found.");
  if (job->status == L"Delivered" || job->status == L"Cancelled")
    throw Error("A closed job cannot be changed.");
  if (labour < 0)
    throw Error("Labour is invalid.");
  const auto previousLabour = job->labour;
  const auto previousTotal = job->total;
  job->labour = labour;
  refreshJob(*job);
  if (job->paid > job->total) {
    job->labour = previousLabour;
    job->total = previousTotal;
    throw Error("Labour is below the amount already paid.");
  }
}

void setJobStatus(Shop &shop, const std::wstring &jobId, const std::wstring &status) {
  auto *job = findJob(shop, jobId);
  if (!job)
    throw Error("Repair job was not found.");
  if (job->status == L"Cancelled" || job->status == L"Delivered")
    throw Error("A closed job cannot change status.");
  static const wchar_t *flow[] = {L"Received", L"Diagnosing", L"Waiting for parts", L"In repair", L"Ready", L"Delivered"};
  if (status == L"Cancelled") {
    if (job->paid > 0)
      throw Error("Settle or refund recorded payments before cancelling this job.");
    for (const auto &part : job->parts)
      if (auto *product = findProduct(shop, part.productId))
        moveStock(shop, *product, part.qty, L"Cancelled repair", job->number);
    job->parts.clear();
    refreshJob(*job);
  } else {
    int current = -1, next = -1;
    for (int i = 0; i < 6; ++i) {
      if (job->status == flow[i])
        current = i;
      if (status == flow[i])
        next = i;
    }
    if (next < 0)
      throw Error("Unknown repair status.");
    if (next < current)
      throw Error("Repair status can only move forward.");
  }
  job->status = status;
}

void addJobPayment(Shop &shop, const std::wstring &jobId, std::int64_t amount, const std::wstring &method) {
  auto *job = findJob(shop, jobId);
  if (!job)
    throw Error("Repair job was not found.");
  if (job->status == L"Cancelled")
    throw Error("A cancelled job cannot take a payment.");
  if (amount <= 0)
    throw Error("Payment must be greater than zero.");
  if (amount > job->total - job->paid)
    throw Error("Payment is more than the remaining balance.");
  job->paid += amount;
  Payment payment;
  payment.id = nextId(shop, L"Y");
  payment.date = today();
  payment.customerId = job->customerId;
  payment.customerName = job->customerName;
  payment.jobId = job->id;
  payment.amount = amount;
  payment.method = method.empty() ? L"Cash" : method;
  payment.note = L"Payment " + job->number;
  shop.payments.insert(shop.payments.begin(), payment);
}

Dashboard dashboard(const Shop &shop, const std::wstring &day) {
  const std::wstring date = day.empty() ? today() : day;
  const std::wstring month = date.substr(0, 7);
  Dashboard stats;
  stats.customers = static_cast<int>(shop.customers.size());
  for (const auto &invoice : shop.invoices) {
    if (invoice.voided)
      continue;
    if (invoice.date == date)
      stats.salesToday += invoice.total;
    if (invoice.date.rfind(month, 0) == 0)
      stats.salesMonth += invoice.total;
    stats.outstanding += std::max<std::int64_t>(0, invoice.total - invoice.paid);
  }
  for (const auto &job : shop.jobs) {
    if (job.status != L"Delivered" && job.status != L"Cancelled") {
      ++stats.openJobs;
      if (!job.delivery.empty() && job.delivery == date)
        ++stats.dueToday;
      if (!job.delivery.empty() && job.delivery < date)
        ++stats.overdue;
    }
    if (job.status != L"Cancelled")
      stats.outstanding += std::max<std::int64_t>(0, job.total - job.paid);
  }
  for (const auto &product : shop.products)
    if (product.stock <= product.reorder)
      ++stats.lowStock;
  return stats;
}

Shop sampleShop() {
  Shop shop;
  shop.settings.shopName = L"Phoneway Repair Desk";
  shop.settings.phone = L"9876543210";
  shop.settings.address = L"Shop 12, Market Road";
  shop.settings.taxRate = 18;
  Customer customer;
  customer.name = L"Asha Verma";
  customer.phone = L"9000000001";
  customer.address = L"Civil Lines";
  const auto customerId = addCustomer(shop, customer).id;
  Customer second;
  second.name = L"Rohit Singh";
  second.phone = L"9000000002";
  addCustomer(shop, second);
  Product screen;
  screen.sku = L"SCR-A15";
  screen.name = L"A15 display";
  screen.category = L"Parts";
  screen.cost = parseMoney(L"1800");
  screen.price = parseMoney(L"2499");
  screen.reorder = 2;
  const auto screenId = addProduct(shop, screen, 6).id;
  Product battery;
  battery.sku = L"BAT-A15";
  battery.name = L"A15 battery";
  battery.category = L"Parts";
  battery.cost = parseMoney(L"650");
  battery.price = parseMoney(L"999");
  battery.reorder = 2;
  const auto batteryId = addProduct(shop, battery, 4).id;
  Product charger;
  charger.sku = L"CHG-20W";
  charger.name = L"20W charger";
  charger.category = L"Accessories";
  charger.cost = parseMoney(L"280");
  charger.price = parseMoney(L"499");
  charger.reorder = 3;
  addProduct(shop, charger, 1);
  Line line;
  line.productId = batteryId;
  line.qty = 1;
  recordSale(shop, customerId, {line}, 0, parseMoney(L"1178.82"), L"UPI", L"");
  Job job;
  job.customerId = customerId;
  job.device = L"Galaxy A15";
  job.brand = L"Samsung";
  job.model = L"Galaxy A15";
  job.serial = L"356789012345678";
  job.issue = L"Display";
  job.appearance = L"Cracked screen";
  job.suspectedPart = L"A15 display";
  job.diagnosis = L"Display is cracked and touch is not responding.";
  job.delivery = today();
  job.estimate = parseMoney(L"3200");
  const auto jobId = createJob(shop, job).id;
  addJobPart(shop, jobId, screenId, 1);
  setJobLabour(shop, jobId, parseMoney(L"700"));
  setJobStatus(shop, jobId, L"Diagnosing");
  return shop;
}

void saveShop(const std::filesystem::path &path, const Shop &shop) {
  std::filesystem::create_directories(path.parent_path());
  auto temporary = path;
  temporary += L".tmp";
  std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
  if (!out)
    throw Error("The shop file could not be saved.");
  auto text = [&](const std::wstring &value) { return "\"" + escape(value) + "\""; };
  out << "{\n\"version\":1,\n\"nextInvoice\":" << shop.nextInvoice << ",\n\"nextJob\":" << shop.nextJob
      << ",\n\"nextId\":" << shop.nextId << ",\n\"settings\":{";
  out << "\"shopName\":" << text(shop.settings.shopName) << ",\"phone\":" << text(shop.settings.phone)
      << ",\"address\":" << text(shop.settings.address) << ",\"taxId\":" << text(shop.settings.taxId)
      << ",\"taxRate\":" << shop.settings.taxRate << ",\"currency\":" << text(shop.settings.currency)
      << ",\"invoicePrefix\":" << text(shop.settings.invoicePrefix) << ",\"jobPrefix\":" << text(shop.settings.jobPrefix)
      << "},\n\"customers\":[";
  for (size_t i = 0; i < shop.customers.size(); ++i) {
    const auto &c = shop.customers[i];
    if (i)
      out << ',';
    out << "{\"id\":" << text(c.id) << ",\"name\":" << text(c.name) << ",\"phone\":" << text(c.phone)
        << ",\"email\":" << text(c.email) << ",\"address\":" << text(c.address) << ",\"notes\":" << text(c.notes) << '}';
  }
  out << "],\n\"products\":[";
  for (size_t i = 0; i < shop.products.size(); ++i) {
    const auto &p = shop.products[i];
    if (i)
      out << ',';
    out << "{\"id\":" << text(p.id) << ",\"sku\":" << text(p.sku) << ",\"name\":" << text(p.name)
        << ",\"category\":" << text(p.category) << ",\"cost\":" << p.cost << ",\"price\":" << p.price
        << ",\"stock\":" << p.stock << ",\"reorder\":" << p.reorder << ",\"unit\":" << text(p.unit) << '}';
  }
  out << "],\n\"invoices\":[";
  for (size_t i = 0; i < shop.invoices.size(); ++i) {
    const auto &inv = shop.invoices[i];
    if (i)
      out << ',';
    out << "{\"id\":" << text(inv.id) << ",\"number\":" << text(inv.number) << ",\"date\":" << text(inv.date)
        << ",\"customerId\":" << text(inv.customerId) << ",\"customerName\":" << text(inv.customerName)
        << ",\"customerPhone\":" << text(inv.customerPhone) << ",\"subtotal\":" << inv.subtotal
        << ",\"discount\":" << inv.discount << ",\"tax\":" << inv.tax << ",\"total\":" << inv.total
        << ",\"paid\":" << inv.paid << ",\"method\":" << text(inv.method) << ",\"note\":" << text(inv.note)
        << ",\"status\":" << text(inv.status) << ",\"voided\":" << (inv.voided ? "true" : "false") << ",\"items\":[";
    for (size_t j = 0; j < inv.items.size(); ++j) {
      const auto &item = inv.items[j];
      if (j)
        out << ',';
      out << "{\"productId\":" << text(item.productId) << ",\"sku\":" << text(item.sku) << ",\"name\":" << text(item.name)
          << ",\"qty\":" << item.qty << ",\"price\":" << item.price << ",\"cost\":" << item.cost << '}';
    }
    out << "]}";
  }
  out << "],\n\"jobs\":[";
  for (size_t i = 0; i < shop.jobs.size(); ++i) {
    const auto &job = shop.jobs[i];
    if (i)
      out << ',';
    out << "{\"id\":" << text(job.id) << ",\"number\":" << text(job.number) << ",\"customerId\":" << text(job.customerId)
        << ",\"customerName\":" << text(job.customerName) << ",\"customerPhone\":" << text(job.customerPhone)
        << ",\"device\":" << text(job.device) << ",\"serial\":" << text(job.serial) << ",\"issue\":" << text(job.issue)
        << ",\"accessories\":" << text(job.accessories) << ",\"source\":" << text(job.source)
        << ",\"brand\":" << text(job.brand) << ",\"model\":" << text(job.model)
        << ",\"appearance\":" << text(job.appearance) << ",\"suspectedPart\":" << text(job.suspectedPart)
        << ",\"diagnosis\":" << text(job.diagnosis) << ",\"delivery\":" << text(job.delivery)
        << ",\"photo\":" << text(job.photo) << ",\"lockCode\":" << text(job.lockCode)
        << ",\"snapped\":" << (job.snapped ? "true" : "false")
        << ",\"status\":" << text(job.status)
        << ",\"estimate\":" << job.estimate << ",\"labour\":" << job.labour << ",\"total\":" << job.total
        << ",\"paid\":" << job.paid << ",\"notes\":" << text(job.notes) << ",\"parts\":[";
    for (size_t j = 0; j < job.parts.size(); ++j) {
      const auto &item = job.parts[j];
      if (j)
        out << ',';
      out << "{\"productId\":" << text(item.productId) << ",\"sku\":" << text(item.sku) << ",\"name\":" << text(item.name)
          << ",\"qty\":" << item.qty << ",\"price\":" << item.price << ",\"cost\":" << item.cost << '}';
    }
    out << "]}";
  }
  out << "],\n\"payments\":[";
  for (size_t i = 0; i < shop.payments.size(); ++i) {
    const auto &p = shop.payments[i];
    if (i)
      out << ',';
    out << "{\"id\":" << text(p.id) << ",\"date\":" << text(p.date) << ",\"customerId\":" << text(p.customerId)
        << ",\"customerName\":" << text(p.customerName) << ",\"invoiceId\":" << text(p.invoiceId)
        << ",\"jobId\":" << text(p.jobId) << ",\"amount\":" << p.amount << ",\"method\":" << text(p.method)
        << ",\"note\":" << text(p.note) << '}';
  }
  out << "],\n\"movements\":[";
  for (size_t i = 0; i < shop.movements.size(); ++i) {
    const auto &m = shop.movements[i];
    if (i)
      out << ',';
    out << "{\"id\":" << text(m.id) << ",\"date\":" << text(m.date) << ",\"productId\":" << text(m.productId)
        << ",\"name\":" << text(m.name) << ",\"delta\":" << m.delta << ",\"reason\":" << text(m.reason)
        << ",\"ref\":" << text(m.ref) << '}';
  }
  out << "]}\n";
  out.flush();
  const bool written = static_cast<bool>(out);
  out.close();
  if (!written) {
    std::filesystem::remove(temporary);
    throw Error("The shop file could not be saved.");
  }
  if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    std::filesystem::remove(temporary);
    throw Error("The shop file could not be saved.");
  }
}

Shop loadShop(const std::filesystem::path &path) {
  std::ifstream in(path, std::ios::binary);
  if (!in)
    throw Error("The shop file could not be opened.");
  std::ostringstream buffer;
  buffer << in.rdbuf();
  const std::string text = buffer.str();
  Reader reader{text};
  Shop shop;
  reader.expect('{');
  auto readLine = [&](Reader &r) {
    Line line;
    r.expect('{');
    while (r.peek() != '}') {
      const auto key = r.string();
      r.expect(':');
      if (key == "productId")
        line.productId = fieldString(r);
      else if (key == "sku")
        line.sku = fieldString(r);
      else if (key == "name")
        line.name = fieldString(r);
      else if (key == "qty")
        line.qty = static_cast<int>(r.integer());
      else if (key == "price")
        line.price = r.integer();
      else if (key == "cost")
        line.cost = r.integer();
      else
        throw Error("Shop file has an unknown field.");
      if (r.peek() == ',')
        ++r.i;
    }
    r.expect('}');
    return line;
  };
  while (reader.peek() != '}') {
    const auto key = reader.string();
    reader.expect(':');
    if (key == "version")
      shop.version = static_cast<int>(reader.integer());
    else if (key == "nextInvoice")
      shop.nextInvoice = static_cast<int>(reader.integer());
    else if (key == "nextJob")
      shop.nextJob = static_cast<int>(reader.integer());
    else if (key == "nextId")
      shop.nextId = static_cast<int>(reader.integer());
    else if (key == "settings") {
      reader.expect('{');
      while (reader.peek() != '}') {
        const auto field = reader.string();
        reader.expect(':');
        if (field == "shopName")
          shop.settings.shopName = fieldString(reader);
        else if (field == "phone")
          shop.settings.phone = fieldString(reader);
        else if (field == "address")
          shop.settings.address = fieldString(reader);
        else if (field == "taxId")
          shop.settings.taxId = fieldString(reader);
        else if (field == "taxRate")
          shop.settings.taxRate = reader.number();
        else if (field == "currency")
          shop.settings.currency = fieldString(reader);
        else if (field == "invoicePrefix")
          shop.settings.invoicePrefix = fieldString(reader);
        else if (field == "jobPrefix")
          shop.settings.jobPrefix = fieldString(reader);
        else
          throw Error("Shop file has an unknown setting.");
        if (reader.peek() == ',')
          ++reader.i;
      }
      reader.expect('}');
    } else if (key == "customers") {
      reader.expect('[');
      while (reader.peek() != ']') {
        Customer customer;
        reader.expect('{');
        while (reader.peek() != '}') {
          const auto field = reader.string();
          reader.expect(':');
          if (field == "id")
            customer.id = fieldString(reader);
          else if (field == "name")
            customer.name = fieldString(reader);
          else if (field == "phone")
            customer.phone = fieldString(reader);
          else if (field == "email")
            customer.email = fieldString(reader);
          else if (field == "address")
            customer.address = fieldString(reader);
          else if (field == "notes")
            customer.notes = fieldString(reader);
          else
            throw Error("Shop file has an unknown customer field.");
          if (reader.peek() == ',')
            ++reader.i;
        }
        reader.expect('}');
        shop.customers.push_back(customer);
        if (reader.peek() == ',')
          ++reader.i;
      }
      reader.expect(']');
    } else if (key == "products") {
      reader.expect('[');
      while (reader.peek() != ']') {
        Product product;
        reader.expect('{');
        while (reader.peek() != '}') {
          const auto field = reader.string();
          reader.expect(':');
          if (field == "id")
            product.id = fieldString(reader);
          else if (field == "sku")
            product.sku = fieldString(reader);
          else if (field == "name")
            product.name = fieldString(reader);
          else if (field == "category")
            product.category = fieldString(reader);
          else if (field == "cost")
            product.cost = reader.integer();
          else if (field == "price")
            product.price = reader.integer();
          else if (field == "stock")
            product.stock = static_cast<int>(reader.integer());
          else if (field == "reorder")
            product.reorder = static_cast<int>(reader.integer());
          else if (field == "unit")
            product.unit = fieldString(reader);
          else
            throw Error("Shop file has an unknown product field.");
          if (reader.peek() == ',')
            ++reader.i;
        }
        reader.expect('}');
        shop.products.push_back(product);
        if (reader.peek() == ',')
          ++reader.i;
      }
      reader.expect(']');
    } else if (key == "invoices") {
      reader.expect('[');
      while (reader.peek() != ']') {
        Invoice invoice;
        reader.expect('{');
        while (reader.peek() != '}') {
          const auto field = reader.string();
          reader.expect(':');
          if (field == "id")
            invoice.id = fieldString(reader);
          else if (field == "number")
            invoice.number = fieldString(reader);
          else if (field == "date")
            invoice.date = fieldString(reader);
          else if (field == "customerId")
            invoice.customerId = fieldString(reader);
          else if (field == "customerName")
            invoice.customerName = fieldString(reader);
          else if (field == "customerPhone")
            invoice.customerPhone = fieldString(reader);
          else if (field == "subtotal")
            invoice.subtotal = reader.integer();
          else if (field == "discount")
            invoice.discount = reader.integer();
          else if (field == "tax")
            invoice.tax = reader.integer();
          else if (field == "total")
            invoice.total = reader.integer();
          else if (field == "paid")
            invoice.paid = reader.integer();
          else if (field == "method")
            invoice.method = fieldString(reader);
          else if (field == "note")
            invoice.note = fieldString(reader);
          else if (field == "status")
            invoice.status = fieldString(reader);
          else if (field == "voided")
            invoice.voided = reader.boolean();
          else if (field == "items") {
            reader.expect('[');
            while (reader.peek() != ']') {
              invoice.items.push_back(readLine(reader));
              if (reader.peek() == ',')
                ++reader.i;
            }
            reader.expect(']');
          } else
            throw Error("Shop file has an unknown invoice field.");
          if (reader.peek() == ',')
            ++reader.i;
        }
        reader.expect('}');
        shop.invoices.push_back(invoice);
        if (reader.peek() == ',')
          ++reader.i;
      }
      reader.expect(']');
    } else if (key == "jobs") {
      reader.expect('[');
      while (reader.peek() != ']') {
        Job job;
        reader.expect('{');
        while (reader.peek() != '}') {
          const auto field = reader.string();
          reader.expect(':');
          if (field == "id")
            job.id = fieldString(reader);
          else if (field == "number")
            job.number = fieldString(reader);
          else if (field == "customerId")
            job.customerId = fieldString(reader);
          else if (field == "customerName")
            job.customerName = fieldString(reader);
          else if (field == "customerPhone")
            job.customerPhone = fieldString(reader);
          else if (field == "device")
            job.device = fieldString(reader);
          else if (field == "serial")
            job.serial = fieldString(reader);
          else if (field == "issue")
            job.issue = fieldString(reader);
          else if (field == "accessories")
            job.accessories = fieldString(reader);
          else if (field == "source")
            job.source = fieldString(reader);
          else if (field == "brand")
            job.brand = fieldString(reader);
          else if (field == "model")
            job.model = fieldString(reader);
          else if (field == "appearance")
            job.appearance = fieldString(reader);
          else if (field == "suspectedPart")
            job.suspectedPart = fieldString(reader);
          else if (field == "diagnosis")
            job.diagnosis = fieldString(reader);
          else if (field == "delivery")
            job.delivery = fieldString(reader);
          else if (field == "photo")
            job.photo = fieldString(reader);
          else if (field == "lockCode")
            job.lockCode = fieldString(reader);
          else if (field == "snapped")
            job.snapped = reader.boolean();
          else if (field == "status")
            job.status = fieldString(reader);
          else if (field == "estimate")
            job.estimate = reader.integer();
          else if (field == "labour")
            job.labour = reader.integer();
          else if (field == "total")
            job.total = reader.integer();
          else if (field == "paid")
            job.paid = reader.integer();
          else if (field == "notes")
            job.notes = fieldString(reader);
          else if (field == "parts") {
            reader.expect('[');
            while (reader.peek() != ']') {
              job.parts.push_back(readLine(reader));
              if (reader.peek() == ',')
                ++reader.i;
            }
            reader.expect(']');
          } else
            throw Error("Shop file has an unknown job field.");
          if (reader.peek() == ',')
            ++reader.i;
        }
        reader.expect('}');
        shop.jobs.push_back(job);
        if (reader.peek() == ',')
          ++reader.i;
      }
      reader.expect(']');
    } else if (key == "payments") {
      reader.expect('[');
      while (reader.peek() != ']') {
        Payment payment;
        reader.expect('{');
        while (reader.peek() != '}') {
          const auto field = reader.string();
          reader.expect(':');
          if (field == "id")
            payment.id = fieldString(reader);
          else if (field == "date")
            payment.date = fieldString(reader);
          else if (field == "customerId")
            payment.customerId = fieldString(reader);
          else if (field == "customerName")
            payment.customerName = fieldString(reader);
          else if (field == "invoiceId")
            payment.invoiceId = fieldString(reader);
          else if (field == "jobId")
            payment.jobId = fieldString(reader);
          else if (field == "amount")
            payment.amount = reader.integer();
          else if (field == "method")
            payment.method = fieldString(reader);
          else if (field == "note")
            payment.note = fieldString(reader);
          else
            throw Error("Shop file has an unknown payment field.");
          if (reader.peek() == ',')
            ++reader.i;
        }
        reader.expect('}');
        shop.payments.push_back(payment);
        if (reader.peek() == ',')
          ++reader.i;
      }
      reader.expect(']');
    } else if (key == "movements") {
      reader.expect('[');
      while (reader.peek() != ']') {
        Movement movement;
        reader.expect('{');
        while (reader.peek() != '}') {
          const auto field = reader.string();
          reader.expect(':');
          if (field == "id")
            movement.id = fieldString(reader);
          else if (field == "date")
            movement.date = fieldString(reader);
          else if (field == "productId")
            movement.productId = fieldString(reader);
          else if (field == "name")
            movement.name = fieldString(reader);
          else if (field == "delta")
            movement.delta = static_cast<int>(reader.integer());
          else if (field == "reason")
            movement.reason = fieldString(reader);
          else if (field == "ref")
            movement.ref = fieldString(reader);
          else
            throw Error("Shop file has an unknown movement field.");
          if (reader.peek() == ',')
            ++reader.i;
        }
        reader.expect('}');
        shop.movements.push_back(movement);
        if (reader.peek() == ',')
          ++reader.i;
      }
      reader.expect(']');
    } else {
      throw Error("Shop file has an unknown section.");
    }
    if (reader.peek() == ',')
      ++reader.i;
  }
  reader.expect('}');
  if (shop.version != 1)
    throw Error("This file is not a Phoneway Shop backup.");
  return shop;
}

} // namespace shop
