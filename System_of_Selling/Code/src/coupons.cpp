#include "coupons.h"
#include "db.h"
#include <algorithm>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <sstream>
namespace Coupons {
namespace {
std::string trim(const std::string &raw){
 const auto first=raw.find_first_not_of(" \t\r\n");return first==std::string::npos?std::string{}:raw.substr(first,raw.find_last_not_of(" \t\r\n")-first+1);
}
std::string normalizeDigits(const std::string &raw){
 std::string result;
 for(std::size_t i=0;i<raw.size();++i){
  const auto a=static_cast<unsigned char>(raw[i]);
  if(i+1<raw.size()){
   const auto b=static_cast<unsigned char>(raw[i+1]);
   if((a==0xd9&&b>=0xa0&&b<=0xa9)||(a==0xdb&&b>=0xb0&&b<=0xb9)){result+=static_cast<char>('0'+b-(a==0xd9?0xa0:0xb0));++i;continue;}
   if(a==0xd9&&(b==0xab||b==0xaa)){result+=b==0xab?'.':'%';++i;continue;}
  }
  result+=raw[i];
 }
 return result;
}
std::string timestamp(){
 const auto now=std::time(nullptr);std::tm local{};
#ifdef _WIN32
 localtime_s(&local,&now);
#else
 localtime_r(&now,&local);
#endif
 char result[32]{};std::strftime(result,sizeof(result),"%Y-%m-%d %H:%M:%S",&local);return result;
}
}
std::string normalize(const std::string &raw){
 auto result=trim(normalizeDigits(raw));
 for(char &c:result)if(c>='a'&&c<='z')c=static_cast<char>(c-'a'+'A');
 return result;
}
bool validCode(const std::string &code){
 if(code.size()<8||code.size()>16)return false;
 int letters=0,digits=0;
 for(char c:code){if(c>='A'&&c<='Z')++letters;else if(c>='0'&&c<='9')++digits;else return false;}
 return letters>=3&&digits>=5;
}
bool parsePercent(const std::string &raw,int &out){
 auto text=trim(normalizeDigits(raw));if(!text.empty()&&text.back()=='%'){text.pop_back();text=trim(text);}
 std::replace(text.begin(),text.end(),',','.');
 int whole=0,fraction=0,digits=0;bool dot=false,any=false;
 for(char c:text){
  if(c=='.'&&!dot&&any){dot=true;continue;}
  if(c<'0'||c>'9')return false;any=true;
  if(dot){if(++digits>2)return false;fraction=10*fraction+c-'0';}
  else{whole=10*whole+c-'0';if(whole>100)return false;}
 }
 if(!any||(dot&&digits==0))return false;
 const int bps=100*whole+fraction*(digits==1?10:1);if(bps<500||bps>10000)return false;
 out=bps;return true;
}
std::string percent(int bps){std::ostringstream s;s<<bps/100<<'.'<<std::setfill('0')<<std::setw(2)<<bps%100;return s.str();}
bool find(const std::string &raw,Coupon &coupon){
 coupon={};const auto code=normalize(raw);if(!validCode(code))return false;
 const auto rows=DB::query("SELECT code,percent_bps,active FROM discount_codes WHERE code="+DB::quote(code)+" LIMIT 1");
 if(rows.empty())return false;
 const int rate=static_cast<int>(number(rows.front(),"percent_bps"));if(rate<500||rate>10000)return false;
 coupon={value(rows.front(),"code"),rate,number(rows.front(),"active")==1};return true;
}
bool save(bool admin,const std::string &raw,int bps,bool editing,std::string &error){
 error.clear();if(!admin){error="Admin permission required.";return false;}
 const auto code=normalize(raw);if(!validCode(code)){error="الكود يجب أن يحتوي على 3 أحرف إنجليزية و5 أرقام على الأقل، وبحد أقصى 16 خانة، دون مسافات أو رموز.";return false;}
 if(bps<500||bps>10000){error="نسبة الخصم يجب أن تكون من 5% إلى 100%.";return false;}
 const auto stamp=DB::quote(timestamp());
 const std::string sql=editing?"UPDATE discount_codes SET percent_bps="+std::to_string(bps)+",updated_at="+stamp+" WHERE code="+DB::quote(code):
 "INSERT INTO discount_codes(code,percent_bps,active,updated_at) VALUES("+DB::quote(code)+","+std::to_string(bps)+",0,"+stamp+")";
 if(!DB::execute(sql)){error=DB::error();if(error.find("UNIQUE constraint failed")!=std::string::npos)error="هذا الكود موجود مسبقاً. أدخل كوداً مختلفاً أو عدّل الكود الموجود.";return false;}
 if(DB::changes()!=1){error="The discount code no longer exists.";return false;}return true;
}
bool update(bool admin,const std::string &originalRaw,const std::string &newRaw,int bps,std::string &error){
 error.clear();if(!admin){error="Admin permission required.";return false;}
 const auto original=normalize(originalRaw),code=normalize(newRaw);
 if(original.empty()||original.size()>40){error="اختر كود الخصم المراد تعديله أولاً.";return false;}
 if(!validCode(code)){error="الكود الجديد يجب أن يحتوي على 3 أحرف إنجليزية و5 أرقام على الأقل، وبحد أقصى 16 خانة، دون رموز أو مسافات.";return false;}
 if(bps<500||bps>10000){error="نسبة الخصم يجب أن تكون من 5% إلى 100%.";return false;}
 // One UPDATE makes changing both name and rate atomic. Active state is kept.
 if(!DB::execute("UPDATE discount_codes SET code="+DB::quote(code)+",percent_bps="+std::to_string(bps)+",updated_at="+DB::quote(timestamp())+" WHERE code="+DB::quote(original))){
  error=DB::error();if(error.find("UNIQUE constraint failed")!=std::string::npos)error="الكود الجديد مستخدم مسبقاً. اختر كوداً مختلفاً.";return false;
 }
 if(DB::changes()!=1){error="الكود الأصلي لم يعد موجوداً. حدّث القائمة وأعد المحاولة.";return false;}return true;
}
bool erase(bool admin,const std::string &raw,std::string &error){
 error.clear();if(!admin){error="Admin permission required.";return false;}
 const auto code=normalize(raw);if(code.empty()||code.size()>40){error="اختر كود الخصم المراد حذفه أولاً.";return false;}
 if(!DB::execute("DELETE FROM discount_codes WHERE code="+DB::quote(code))){error=DB::error();return false;}
 if(DB::changes()!=1){error="الكود لم يعد موجوداً. حدّث القائمة.";return false;}return true;
}
bool setActive(bool admin,const std::string &raw,bool active,std::string &error){
 error.clear();if(!admin){error="Admin permission required.";return false;}
 const auto code=normalize(raw);if(code.empty()||code.size()>40||(active&&!validCode(code))){error="الكود لا يطابق الشروط الجديدة: 3 أحرف إنجليزية و5 أرقام على الأقل، وبحد أقصى 16 خانة.";return false;}
 if(active){Coupon coupon;if(!find(code,coupon)){error="نسبة الخصم يجب أن تكون من 5% إلى 100%.";return false;}}
 if(!DB::execute("UPDATE discount_codes SET active="+std::string(active?"1":"0")+",updated_at="+DB::quote(timestamp())+" WHERE code="+DB::quote(code))){error=DB::error();return false;}
 if(DB::changes()!=1){error="The discount code no longer exists.";return false;}return true;
}
double discount(double subtotal,int bps){
 if(!std::isfinite(subtotal)||subtotal<0||bps<500||bps>10000)return 0;
 return std::min(subtotal,std::round(subtotal*bps/10000.0*1000.0)/1000.0);
}
}
