#pragma once
#include <string>
namespace Auth {
bool configured();
bool verifyLogoutPassword(const std::string &password);
bool setLogoutPassword(const std::string &password,std::string &error);
bool shiftConfigured();
bool verifyShiftPassword(const std::string &password);
bool setShiftPassword(const std::string &password,std::string &error);
bool invoiceConfigured();
bool verifyInvoicePassword(const std::string &password);
bool setInvoicePassword(const std::string &password,std::string &error);
}
