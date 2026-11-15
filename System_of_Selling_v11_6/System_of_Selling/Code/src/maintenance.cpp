#include "maintenance.h"
#include "db.h"
#include <chrono>
#include <filesystem>
namespace Maintenance {
bool freshStart(bool admin,std::wstring &backupPath,std::string &error){
 backupPath.clear();error.clear();
 if(!admin){error="هذه العملية متاحة لحساب Admin فقط.";return false;}
 const auto before=DB::query("PRAGMA data_version");
 if(before.empty()){error="تعذر التحقق من قاعدة البيانات: "+DB::error();return false;}
 try{
  const std::filesystem::path folder(DB::backupDirectory());
  const auto tick=std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
  auto candidate=folder/(L"FreshStart-Before-"+wide(tick)+L".sqlite3");
  for(unsigned suffix=1;std::filesystem::exists(candidate);++suffix)candidate=folder/(L"FreshStart-Before-"+wide(tick)+L"-"+std::to_wstring(suffix)+L".sqlite3");
  std::wstring backupError;
  if(!DB::backup(candidate.wstring(),backupError)){error="لم يبدأ المسح لأن النسخة الاحتياطية لم تُحفظ: "+utf8(backupError);return false;}
  backupPath=candidate.wstring();
 }catch(const std::exception &exception){error="تعذر تجهيز النسخة الاحتياطية؛ لم يبدأ المسح: "+std::string(exception.what());return false;}
 if(!DB::execute("BEGIN IMMEDIATE")){error="لم يبدأ المسح: "+DB::error();return false;}
 auto rollback=[&](const std::string &reason){error=reason;DB::execute("ROLLBACK");return false;};
 // A different instance may have saved a sale during backup. Never delete a
 // version newer than the backup: lock writers, compare, and abort if changed.
 const auto after=DB::query("PRAGMA data_version");
 if(after.empty())return rollback("تعذر التحقق من البيانات بعد النسخ: "+DB::error());
 if(value(before.front(),"data_version")!=value(after.front(),"data_version"))return rollback("تغيّرت البيانات أثناء إنشاء النسخة الاحتياطية. أغلق النسخ الأخرى من البرنامج وأعد المحاولة؛ لم تُمسح البيانات.");
 for(const char *sql:{"DELETE FROM invoice_items","DELETE FROM invoices","DELETE FROM products","DELETE FROM shifts","DELETE FROM sqlite_sequence WHERE name IN ('invoice_items','invoices','products','shifts')"}){
  if(!DB::execute(sql))return rollback("فشل المسح، وتم التراجع عن العملية: "+DB::error());
 }
 if(!DB::execute("COMMIT"))return rollback("لم يكتمل حفظ البداية الجديدة: "+DB::error());
 return true;
}
}
