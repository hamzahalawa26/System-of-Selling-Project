#include <windows.h>
#include <bcrypt.h>
#include <array>
#include <algorithm>
#include <sstream>
#include <vector>
#include "auth.h"
#include "db.h"
namespace {
constexpr unsigned long long iterations=200000;
struct Credential {unsigned long long rounds=0;std::vector<unsigned char> salt,hash;};
std::string hex(const unsigned char *data,size_t size){const char *digits="0123456789abcdef";std::string s;for(size_t i=0;i<size;++i){s+=digits[data[i]>>4];s+=digits[data[i]&15];}return s;}
bool unhex(const std::string &s,std::vector<unsigned char> &out){if(s.size()%2)return false;out.clear();auto digit=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;};for(size_t i=0;i<s.size();i+=2){int a=digit(s[i]),b=digit(s[i+1]);if(a<0||b<0)return false;out.push_back((unsigned char)(a*16+b));}return true;}
bool readCredential(const char *key,Credential &c){
 const std::string setting=DB::setting(key);if(std::count(setting.begin(),setting.end(),'$')!=3)return false;std::istringstream stream(setting);std::string scheme,rounds,salt,hash,extra;
 if(!std::getline(stream,scheme,'$')||!std::getline(stream,rounds,'$')||!std::getline(stream,salt,'$')||!std::getline(stream,hash,'$')||std::getline(stream,extra,'$')||scheme!="pbkdf2-sha256")return false;
 try{size_t used=0;c.rounds=std::stoull(rounds,&used);if(used!=rounds.size()||c.rounds<10000||c.rounds>1000000)return false;}catch(...){return false;}
 return unhex(salt,c.salt)&&unhex(hash,c.hash)&&c.salt.size()==16&&c.hash.size()==32;
}
bool derive(const std::string &password,const Credential &c,std::array<unsigned char,32> &out){
 if(password.size()>1024)return false;
 BCRYPT_ALG_HANDLE algorithm=nullptr;
 if(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,BCRYPT_ALG_HANDLE_HMAC_FLAG)<0)return false;
 const NTSTATUS status=BCryptDeriveKeyPBKDF2(algorithm,(PUCHAR)password.data(),(ULONG)password.size(),(PUCHAR)c.salt.data(),(ULONG)c.salt.size(),c.rounds,out.data(),(ULONG)out.size(),0);
 BCryptCloseAlgorithmProvider(algorithm,0);return status>=0;
}
}
namespace Auth {
bool configuredFor(const char *key){Credential c;return readCredential(key,c);}
bool verifyFor(const char *key,const std::string &password){
 Credential c;std::array<unsigned char,32> actual{};if(!readCredential(key,c)||!derive(password,c,actual))return false;
 unsigned char difference=0;for(size_t i=0;i<actual.size();++i)difference=(unsigned char)(difference|(actual[i]^c.hash[i]));SecureZeroMemory(actual.data(),actual.size());return difference==0;
}
bool setFor(const char *key,const std::string &password,std::string &error){
 if(password.size()<4||password.size()>1024){error="استخدم كلمة مرور من 4 أحرف على الأقل.";return false;}
 Credential c;c.rounds=iterations;c.salt.resize(16);
 if(BCryptGenRandom(nullptr,c.salt.data(),(ULONG)c.salt.size(),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0){error="تعذر توليد حماية كلمة المرور.";return false;}
 std::array<unsigned char,32> hash{};if(!derive(password,c,hash)){error="تعذر حماية كلمة المرور في Windows.";return false;}
 const std::string encoded="pbkdf2-sha256$"+std::to_string(iterations)+"$"+hex(c.salt.data(),c.salt.size())+"$"+hex(hash.data(),hash.size());SecureZeroMemory(hash.data(),hash.size());
 if(!DB::setSetting(key,encoded)){error=DB::error();return false;}return true;
}
bool configured(){return configuredFor("logout_password_hash");}
bool verifyLogoutPassword(const std::string &password){return verifyFor("logout_password_hash",password);}
bool setLogoutPassword(const std::string &password,std::string &error){return setFor("logout_password_hash",password,error);}
bool shiftConfigured(){return configuredFor("shift_password_hash");}
bool verifyShiftPassword(const std::string &password){return verifyFor("shift_password_hash",password);}
bool setShiftPassword(const std::string &password,std::string &error){return setFor("shift_password_hash",password,error);}
bool invoiceConfigured(){return configuredFor("invoice_password_hash");}
bool verifyInvoicePassword(const std::string &password){return verifyFor("invoice_password_hash",password);}
bool setInvoicePassword(const std::string &password,std::string &error){return setFor("invoice_password_hash",password,error);}
}
