#pragma once

#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace shop {

struct Settings {
  std::wstring shopName = L"Phoneway Shop";
  std::wstring phone;
  std::wstring address;
  std::wstring taxId;
  double taxRate = 0;
  std::wstring currency = L"₹";
  std::wstring invoicePrefix = L"INV";
  std::wstring jobPrefix = L"JOB";
};

struct Customer {
  std::wstring id;
  std::wstring name;
  std::wstring phone;
  std::wstring email;
  std::wstring address;
  std::wstring notes;
};

struct Product {
  std::wstring id;
  std::wstring sku;
  std::wstring name;
  std::wstring category = L"General";
  std::int64_t cost = 0;
  std::int64_t price = 0;
  int stock = 0;
  int reorder = 0;
  std::wstring unit = L"pcs";
};

struct Line {
  std::wstring productId;
  std::wstring sku;
  std::wstring name;
  int qty = 0;
  std::int64_t price = 0;
  std::int64_t cost = 0;
};

struct Invoice {
  std::wstring id;
  std::wstring number;
  std::wstring date;
  std::wstring customerId;
  std::wstring customerName;
  std::wstring customerPhone;
  std::vector<Line> items;
  std::int64_t subtotal = 0;
  std::int64_t discount = 0;
  std::int64_t tax = 0;
  std::int64_t total = 0;
  std::int64_t paid = 0;
  std::wstring method = L"Cash";
  std::wstring note;
  std::wstring status = L"Unpaid";
  bool voided = false;
};

struct Job {
  std::wstring id;
  std::wstring number;
  std::wstring customerId;
  std::wstring customerName;
  std::wstring customerPhone;
  std::wstring device;
  std::wstring serial;
  std::wstring issue;
  std::wstring accessories;
  std::wstring source = L"Customer";
  std::wstring brand;
  std::wstring model;
  std::wstring appearance;
  std::wstring suspectedPart;
  std::wstring diagnosis;
  std::wstring delivery;
  std::wstring photo;
  std::wstring lockCode;
  bool snapped = false;
  std::wstring status = L"Received";
  std::int64_t estimate = 0;
  std::vector<Line> parts;
  std::int64_t labour = 0;
  std::int64_t total = 0;
  std::int64_t paid = 0;
  std::wstring notes;
};

struct Payment {
  std::wstring id;
  std::wstring date;
  std::wstring customerId;
  std::wstring customerName;
  std::wstring invoiceId;
  std::wstring jobId;
  std::int64_t amount = 0;
  std::wstring method;
  std::wstring note;
};

struct Movement {
  std::wstring id;
  std::wstring date;
  std::wstring productId;
  std::wstring name;
  int delta = 0;
  std::wstring reason;
  std::wstring ref;
};

struct Shop {
  int version = 1;
  Settings settings;
  std::vector<Customer> customers;
  std::vector<Product> products;
  std::vector<Invoice> invoices;
  std::vector<Job> jobs;
  std::vector<Payment> payments;
  std::vector<Movement> movements;
  int nextInvoice = 1;
  int nextJob = 1;
  int nextId = 1;
};

struct Totals {
  std::int64_t subtotal = 0;
  std::int64_t discount = 0;
  std::int64_t tax = 0;
  std::int64_t total = 0;
};

struct Dashboard {
  std::int64_t salesToday = 0;
  std::int64_t salesMonth = 0;
  int openJobs = 0;
  int dueToday = 0;
  int overdue = 0;
  int lowStock = 0;
  std::int64_t outstanding = 0;
  int customers = 0;
};

class Error : public std::runtime_error {
public:
  explicit Error(const std::string &message) : std::runtime_error(message) {}
};

std::wstring today();
std::wstring addDays(int days);
std::int64_t parseMoney(const std::wstring &text);
std::wstring formatMoney(std::int64_t minor, const std::wstring &symbol = L"₹");
Totals invoiceTotals(const std::vector<Line> &items, std::int64_t discount, double taxRate);

Customer &addCustomer(Shop &shop, Customer input);
void deleteCustomer(Shop &shop, const std::wstring &id);
Product &addProduct(Shop &shop, Product input, int openingStock);
void adjustStock(Shop &shop, const std::wstring &id, int delta, const std::wstring &reason);
Invoice &recordSale(Shop &shop, const std::wstring &customerId, std::vector<Line> items,
                    std::int64_t discount, std::int64_t paid, const std::wstring &method,
                    const std::wstring &note);
void voidSale(Shop &shop, const std::wstring &id);
void addInvoicePayment(Shop &shop, const std::wstring &invoiceId, std::int64_t amount, const std::wstring &method);
Job &createJob(Shop &shop, Job input);
void addJobPart(Shop &shop, const std::wstring &jobId, const std::wstring &productId, int qty);
void setJobLabour(Shop &shop, const std::wstring &jobId, std::int64_t labour);
void setJobStatus(Shop &shop, const std::wstring &jobId, const std::wstring &status);
void addJobPayment(Shop &shop, const std::wstring &jobId, std::int64_t amount, const std::wstring &method);
Dashboard dashboard(const Shop &shop, const std::wstring &day = L"");
Shop sampleShop();
void saveShop(const std::filesystem::path &path, const Shop &shop);
Shop loadShop(const std::filesystem::path &path);

Customer *findCustomer(Shop &shop, const std::wstring &id);
Product *findProduct(Shop &shop, const std::wstring &id);
Invoice *findInvoice(Shop &shop, const std::wstring &id);
Job *findJob(Shop &shop, const std::wstring &id);

} // namespace shop
