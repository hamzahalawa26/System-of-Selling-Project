#pragma once
#include <string>
namespace Coupons {
struct Coupon {std::string code;int basisPoints=0;bool active=false;};
std::string normalize(const std::string &code);
bool validCode(const std::string &code);
bool parsePercent(const std::string &text,int &basisPoints);
std::string percent(int basisPoints);
bool find(const std::string &code,Coupon &coupon);
bool save(bool admin,const std::string &code,int basisPoints,bool editing,std::string &error);
// Editing/deleting a code never changes snapshots on existing invoices.
bool update(bool admin,const std::string &originalCode,const std::string &newCode,int basisPoints,std::string &error);
bool erase(bool admin,const std::string &code,std::string &error);
bool setActive(bool admin,const std::string &code,bool active,std::string &error);
double discount(double subtotal,int basisPoints);
}
