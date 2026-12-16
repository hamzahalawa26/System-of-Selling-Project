#include "db.h"
#include <windows.h>
#include <shlobj.h>
#include <objbase.h>
#include <filesystem>
#include <cstdlib>
#include <sstream>
#include <fstream>
#include <chrono>

struct sqlite3;
struct sqlite3_backup;
using sqlite_callback = int (*)(void*,int,char**,char**);
namespace {
 HMODULE library = nullptr;
 sqlite3 *connection = nullptr;
 std::string lastError;
 std::wstring dbPath;
 using Open = int (__cdecl *)(const char*,sqlite3**);
 using Close = int (__cdecl *)(sqlite3*);
 using Exec = int (__cdecl *)(sqlite3*,const char*,sqlite_callback,void*,char**);
 using Free = void (__cdecl *)(void*);
 using LastId = long long (__cdecl *)(sqlite3*);
 using Changes = int (__cdecl *)(sqlite3*);
 Open fnOpen=nullptr; Close fnClose=nullptr; Exec fnExec=nullptr; Free fnFree=nullptr; LastId fnLastId=nullptr; Changes fnChanges=nullptr;
 int __cdecl collect(void *ctx,int cols,char **values,char **names) {
   auto *rows=static_cast<Rows*>(ctx); Row row;
   for(int i=0;i<cols;++i) row[names[i]?names[i]:""]=values[i]?values[i]:"";
   rows->push_back(std::move(row)); return 0;
 }
 bool run(const std::string &sql,Rows *rows) {
   if(!connection || !fnExec) {lastError="Database is not open";return false;}
   char *message=nullptr;
   int result=fnExec(connection,sql.c_str(),rows?collect:nullptr,rows,&message);
   if(result!=0){lastError=message?message:"SQLite operation failed"; if(message&&fnFree)fnFree(message);return false;}
   if(message&&fnFree)fnFree(message); lastError.clear(); return true;
 }
}
std::string utf8(const std::wstring &s){if(s.empty())return {};int n=WideCharToMultiByte(CP_UTF8,0,s.data(),(int)s.size(),nullptr,0,nullptr,nullptr);std::string out(n,'\0');WideCharToMultiByte(CP_UTF8,0,s.data(),(int)s.size(),out.data(),n,nullptr,nullptr);return out;}
std::wstring wide(const std::string &s){if(s.empty())return {};int n=MultiByteToWideChar(CP_UTF8,0,s.data(),(int)s.size(),nullptr,0);std::wstring out(n,L'\0');MultiByteToWideChar(CP_UTF8,0,s.data(),(int)s.size(),out.data(),n);return out;}
std::string value(const Row &r,const char *k){auto it=r.find(k);return it==r.end()?"":it->second;}
double number(const Row &r,const char *k){try{return std::stod(value(r,k));}catch(...){return 0;}}
namespace DB {
std::wstring path(){return dbPath;}
std::string error(){return lastError;}
std::string quote(const std::string &v){std::string o="'";for(char c:v){if(c=='\'')o+='\'';o+=c;}return o+"'";}
Rows query(const std::string &s){Rows r;run(s,&r);return r;}
bool execute(const std::string &s){return run(s,nullptr);}
long long lastId(){return connection&&fnLastId?fnLastId(connection):0;}
int changes(){return connection&&fnChanges?fnChanges(connection):0;}
std::string setting(const std::string &key,const std::string &fallback){auto rows=query("SELECT value FROM settings WHERE key="+quote(key)+" LIMIT 1");return rows.empty()?fallback:value(rows.front(),"value");}
bool setSetting(const std::string &key,const std::string &v){return execute("INSERT OR REPLACE INTO settings(key,value) VALUES("+quote(key)+","+quote(v)+")");}
std::wstring backupDirectory(){
 PWSTR folder=nullptr;
 if(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents,0,nullptr,&folder))){std::filesystem::path result=std::filesystem::path(folder)/L"SystemOfSelling_Backups";CoTaskMemFree(folder);return result.wstring();}
 return (std::filesystem::path(dbPath).parent_path()/L"Backups").wstring();
}
bool backup(const std::wstring &destination,std::wstring &err){
 using Init=sqlite3_backup* (__cdecl *)(sqlite3*,const char*,sqlite3*,const char*);
 using Step=int (__cdecl *)(sqlite3_backup*,int);
 using Finish=int (__cdecl *)(sqlite3_backup*);
 if(!connection||!library){err=L"قاعدة البيانات غير مفتوحة.";return false;}
 const auto init=reinterpret_cast<Init>(GetProcAddress(library,"sqlite3_backup_init"));
 const auto step=reinterpret_cast<Step>(GetProcAddress(library,"sqlite3_backup_step"));
 const auto finish=reinterpret_cast<Finish>(GetProcAddress(library,"sqlite3_backup_finish"));
 if(!init||!step||!finish){err=L"محرك SQLite في Windows لا يتيح النسخ الاحتياطي.";return false;}
 std::filesystem::path temporary;sqlite3 *target=nullptr;
 try{
  const std::filesystem::path output(destination);
  if(destination.empty()||std::filesystem::is_directory(output)){err=L"اختر اسم ملف للنسخة الاحتياطية.";return false;}
  if(std::filesystem::exists(output)&&std::filesystem::equivalent(output,std::filesystem::path(dbPath))){err=L"اختر ملفاً مختلفاً عن قاعدة البيانات الأصلية.";return false;}
  if(!output.parent_path().empty())std::filesystem::create_directories(output.parent_path());
  GUID guid{};wchar_t unique[40]{};if(FAILED(CoCreateGuid(&guid))||!StringFromGUID2(guid,unique,40)){err=L"تعذر إنشاء ملف النسخة المؤقتة.";return false;}
  temporary=output;temporary+=std::wstring(unique)+L".tmp";
  if(fnOpen(utf8(temporary.wstring()).c_str(),&target)!=0){if(target)fnClose(target);target=nullptr;std::filesystem::remove(temporary);err=L"تعذر إنشاء النسخة. تحقق من صلاحيات المجلد ومساحة القرص.";return false;}
  auto *job=init(target,"main",connection,"main");
  int result=-1,finished=-1;if(job){result=step(job,-1);finished=finish(job);}
  const int closed=fnClose(target);target=nullptr;
  if(result!=101||finished!=0||closed!=0){std::filesystem::remove(temporary);err=L"لم تكتمل نسخة قاعدة البيانات؛ بقيت النسخة السابقة محفوظة.";return false;}
  // Managed image files have immutable GUID names; keep an incremental copy beside the database.
  const auto images=std::filesystem::path(dbPath).parent_path()/L"images";
  if(std::filesystem::exists(images)){
   const auto imageCopy=output.parent_path()/L"SystemOfSelling_Images";
   std::filesystem::create_directories(imageCopy);
   for(const auto &item:std::filesystem::directory_iterator(images))if(item.is_regular_file())std::filesystem::copy_file(item.path(),imageCopy/item.path().filename(),std::filesystem::copy_options::skip_existing);
  }
  if(!MoveFileExW(temporary.c_str(),output.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){std::filesystem::remove(temporary);err=L"تعذر نقل النسخة المكتملة إلى مكان الحفظ؛ لم تُحذف النسخة السابقة.";return false;}
  return true;
 }catch(...){if(target)fnClose(target);if(!temporary.empty()){std::error_code ec;std::filesystem::remove(temporary,ec);}err=L"تعذر حفظ نسخة المبيعات أو الصور. تحقق من المجلد ومساحة القرص.";return false;}
}
bool exportSalesCsv(const std::wstring &destination,std::wstring &err){
 err.clear();
 const auto rows=query("SELECT invoice_no,order_no,date,seller_key,seller_name,subtotal,discount_amount,grand_total,pay_method,paid_amount,change_amount,remaining_debt,sale_status FROM invoices ORDER BY id");
 if(!lastError.empty()){err=L"تعذر قراءة الفواتير: "+wide(lastError);return false;}
 const auto cell=[](std::string text){
  // Prevent spreadsheet formula execution when a name or note starts with an operator.
  if(!text.empty()&&(text[0]=='='||text[0]=='+'||text[0]=='-'||text[0]=='@'||text[0]=='\t'||text[0]=='\r'))text.insert(text.begin(),'\'');
  std::string out="\"";for(char c:text){if(c=='\"')out+='\"';out+=c;}return out+'\"';
 };
 const std::filesystem::path output(destination),temporary=output.wstring()+L".tmp";
 try{
  std::ofstream file(temporary,std::ios::binary|std::ios::trunc);
  if(!file){err=L"تعذر إنشاء ملف المبيعات CSV.";return false;}
  file.write("\xef\xbb\xbf",3); // UTF-8 BOM for Excel and Arabic names.
  file<<"invoice_no,order_no,date,seller_key,seller_name,subtotal,discount_amount,grand_total,pay_method,paid_amount,change_amount,remaining_debt,sale_status\r\n";
  for(const auto &row:rows){
   bool first=true;for(const char *key:{"invoice_no","order_no","date","seller_key","seller_name","subtotal","discount_amount","grand_total","pay_method","paid_amount","change_amount","remaining_debt","sale_status"}){
    if(!first)file<<',';first=false;file<<cell(value(row,key));
   }file<<"\r\n";
  }
  file.close();if(!file){err=L"لم يكتمل حفظ ملف المبيعات CSV.";std::filesystem::remove(temporary);return false;}
  if(!MoveFileExW(temporary.c_str(),output.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
   err=L"تعذر نقل ملف CSV المكتمل إلى مكان الحفظ.";std::filesystem::remove(temporary);return false;
  }
  return true;
 }catch(...){std::error_code ignored;std::filesystem::remove(temporary,ignored);err=L"تعذر كتابة ملف CSV في المجلد المختار.";return false;}
}
bool restore(const std::wstring &source,std::wstring &safetyBackup,std::wstring &err){
 safetyBackup.clear();err.clear();
 using OpenV2=int (__cdecl *)(const char*,sqlite3**,int,const char*);
 using Init=sqlite3_backup* (__cdecl *)(sqlite3*,const char*,sqlite3*,const char*);
 using Step=int (__cdecl *)(sqlite3_backup*,int);
 using Finish=int (__cdecl *)(sqlite3_backup*);
 const auto openV2=reinterpret_cast<OpenV2>(library?GetProcAddress(library,"sqlite3_open_v2"):nullptr);
 const auto init=reinterpret_cast<Init>(library?GetProcAddress(library,"sqlite3_backup_init"):nullptr);
 const auto step=reinterpret_cast<Step>(library?GetProcAddress(library,"sqlite3_backup_step"):nullptr);
 const auto finish=reinterpret_cast<Finish>(library?GetProcAddress(library,"sqlite3_backup_finish"):nullptr);
 if(!connection||!openV2||!init||!step||!finish){err=L"تعذر تهيئة استرجاع SQLite.";return false;}
 const std::filesystem::path input(source);
 try{
  if(source.empty()||!std::filesystem::is_regular_file(input)||std::filesystem::equivalent(input,std::filesystem::path(dbPath))){err=L"اختر ملف نسخة SQLite مختلفًا عن قاعدة النظام الحالية.";return false;}
  std::ifstream header(input,std::ios::binary);char signature[16]{};header.read(signature,16);
  if(header.gcount()!=16||std::string(signature,16)!=std::string("SQLite format 3\0",16)){err=L"الملف المختار ليس نسخة SQLite سليمة.";return false;}
 }catch(...){err=L"تعذر قراءة ملف النسخة المختارة.";return false;}
 sqlite3 *inputDb=nullptr;
 if(openV2(utf8(source).c_str(),&inputDb,1,nullptr)!=0){if(inputDb)fnClose(inputDb);err=L"تعذر فتح النسخة للقراءة.";return false;}
 auto readFrom=[&](sqlite3 *db,const char *sql,Rows &rows){char *message=nullptr;int result=fnExec(db,sql,collect,&rows,&message);if(message)fnFree(message);return result==0;};
 Rows check,tables,brokenLinks;
 const bool valid=readFrom(inputDb,"PRAGMA integrity_check",check)&&check.size()==1&&value(check.front(),"integrity_check")=="ok"&&
  readFrom(inputDb,"SELECT name FROM sqlite_master WHERE type='table' AND name IN ('users','products','invoices','invoice_items','settings','shifts','discount_codes')",tables)&&tables.size()==7&&
  readFrom(inputDb,"PRAGMA foreign_key_check",brokenLinks)&&brokenLinks.empty();
 if(!valid){fnClose(inputDb);err=L"النسخة تالفة أو ليست قاعدة System of Selling كاملة. لم تتغير بيانات النظام.";return false;}
 try{
  const auto folder=std::filesystem::path(backupDirectory());std::filesystem::create_directories(folder);
  const auto tick=std::to_wstring(std::chrono::system_clock::now().time_since_epoch().count());
  const auto safety=folder/(L"Restore-Before-"+tick+L".sqlite3");
  std::wstring backupError;if(!backup(safety.wstring(),backupError)){fnClose(inputDb);err=L"لم يبدأ الاسترجاع لأن نسخة الأمان فشلت: "+backupError;return false;}
  safetyBackup=safety.wstring();
 }catch(...){fnClose(inputDb);err=L"تعذر تجهيز نسخة الأمان؛ لم يبدأ الاسترجاع.";return false;}
 auto apply=[&](sqlite3 *from){auto *job=init(connection,"main",from,"main");if(!job)return false;const int result=step(job,-1),done=finish(job);return result==101&&done==0;};
 if(!apply(inputDb)){
  fnClose(inputDb);sqlite3 *safety=nullptr;bool recovered=false;
  if(openV2(utf8(safetyBackup).c_str(),&safety,1,nullptr)==0)recovered=apply(safety);
  if(safety)fnClose(safety);
  err=recovered?L"فشل الاسترجاع وأُعيدت البيانات السابقة. نسخة الأمان: "+safetyBackup:L"فشل الاسترجاع. أوقف العمل واحتفظ بنسخة الأمان: "+safetyBackup;
  return false;
 }
 fnClose(inputDb);
 // Reopen through the ordinary migration path so older valid backups can upgrade.
 close();std::wstring reopenError;
 if(!open(reopenError)){
  try{std::filesystem::copy_file(safetyBackup,dbPath,std::filesystem::copy_options::overwrite_existing);}catch(...){err=L"تعذر فتح النسخة المسترجعة وإعادة نسخة الأمان. الملف الآمن: "+safetyBackup;return false;}
  std::wstring recoveryError;if(!open(recoveryError))err=L"تعذر إعادة فتح النظام بعد الاسترجاع. احتفظ بنسخة الأمان: "+safetyBackup;
  else err=L"تعذر فتح النسخة المسترجعة، فاستعدنا البيانات السابقة. نسخة الأمان: "+safetyBackup;
  return false;
 }
 try{
  const auto images=input.parent_path()/L"SystemOfSelling_Images";
  if(std::filesystem::is_directory(images)){
   const auto target=std::filesystem::path(dbPath).parent_path()/L"images";std::filesystem::create_directories(target);
   for(const auto &item:std::filesystem::directory_iterator(images))if(item.is_regular_file())std::filesystem::copy_file(item.path(),target/item.path().filename(),std::filesystem::copy_options::skip_existing);
  }
 }catch(...){err=L"تم استرجاع قاعدة البيانات، لكن تعذر نسخ بعض الصور. انسخ مجلد SystemOfSelling_Images الموجود بجانب النسخة إلى مجلد صور النظام.";}
 return true;
}
void close(){if(connection&&fnClose)fnClose(connection);connection=nullptr;if(library)FreeLibrary(library);library=nullptr;fnOpen=nullptr;fnClose=nullptr;fnExec=nullptr;fnFree=nullptr;fnLastId=nullptr;fnChanges=nullptr;}
bool open(std::wstring &err){
 library=LoadLibraryW(L"winsqlite3.dll");
 if(!library){err=L"Windows SQLite (winsqlite3.dll) not available. Windows 10/11 is required.";return false;}
 fnOpen=reinterpret_cast<Open>(GetProcAddress(library,"sqlite3_open"));
 fnClose=reinterpret_cast<Close>(GetProcAddress(library,"sqlite3_close"));
 fnExec=reinterpret_cast<Exec>(GetProcAddress(library,"sqlite3_exec"));
 fnFree=reinterpret_cast<Free>(GetProcAddress(library,"sqlite3_free"));
 fnLastId=reinterpret_cast<LastId>(GetProcAddress(library,"sqlite3_last_insert_rowid"));
 fnChanges=reinterpret_cast<Changes>(GetProcAddress(library,"sqlite3_changes"));
 if(!fnOpen||!fnClose||!fnExec||!fnFree||!fnLastId||!fnChanges){err=L"SQLite API missing from Windows";close();return false;}
 PWSTR folder=nullptr;
 if(FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&folder))){err=L"Cannot locate AppData";close();return false;}
 const std::wstring appData(folder);CoTaskMemFree(folder);
 const std::filesystem::path legacyPath(appData+L"\\JordanPOS\\jordan_pos.sqlite3");
 dbPath=appData+L"\\SystemOfSelling\\system_of_selling.sqlite3";
 try{
   std::filesystem::create_directories(std::filesystem::path(dbPath).parent_path());
   if(!std::filesystem::exists(dbPath)&&std::filesystem::exists(legacyPath))
     std::filesystem::copy_file(legacyPath,dbPath,std::filesystem::copy_options::none);
 }
 catch(...){err=L"Cannot create database directory";close();return false;}
 if(fnOpen(utf8(dbPath).c_str(),&connection)!=0){err=L"Cannot open SQLite database";close();return false;}
 // Preserve the Qt project's original table and column names for migration.
 const char *schema=R"SQL(
 PRAGMA foreign_keys=ON;
 CREATE TABLE IF NOT EXISTS products(id INTEGER PRIMARY KEY AUTOINCREMENT,name TEXT NOT NULL,price REAL NOT NULL DEFAULT 0,wholesale_price REAL NOT NULL DEFAULT 0,cost_price REAL NOT NULL DEFAULT 0,stock INTEGER NOT NULL DEFAULT 0,category TEXT DEFAULT '',image BLOB,image_path TEXT DEFAULT '',barcode TEXT DEFAULT '',stock_limited INTEGER NOT NULL DEFAULT 0,expiry_date TEXT NOT NULL DEFAULT '');
 CREATE TABLE IF NOT EXISTS invoices(id INTEGER PRIMARY KEY AUTOINCREMENT,invoice_no TEXT NOT NULL,date TEXT NOT NULL,customer TEXT DEFAULT '',customer_phone TEXT DEFAULT '',seller_key TEXT DEFAULT '',seller_name TEXT DEFAULT '',subtotal REAL DEFAULT 0,discount_amount REAL DEFAULT 0,tax REAL DEFAULT 0,grand_total REAL DEFAULT 0,pay_method TEXT DEFAULT 'cash',paid_amount REAL DEFAULT 0,change_amount REAL DEFAULT 0,remaining_debt REAL DEFAULT 0,manual INTEGER DEFAULT 0,note TEXT DEFAULT '');
 CREATE TABLE IF NOT EXISTS invoice_items(id INTEGER PRIMARY KEY AUTOINCREMENT,invoice_id INTEGER NOT NULL,product_id INTEGER,name TEXT NOT NULL,price REAL NOT NULL,cost_price REAL NOT NULL DEFAULT 0,qty INTEGER NOT NULL,FOREIGN KEY(invoice_id) REFERENCES invoices(id) ON DELETE CASCADE);
 CREATE TABLE IF NOT EXISTS users(key TEXT PRIMARY KEY,display_name TEXT NOT NULL,password TEXT NOT NULL,role TEXT NOT NULL DEFAULT 'user');
 CREATE TABLE IF NOT EXISTS settings(key TEXT PRIMARY KEY,value TEXT);
 CREATE TABLE IF NOT EXISTS discount_codes(code TEXT PRIMARY KEY COLLATE NOCASE,percent_bps INTEGER NOT NULL CHECK(percent_bps BETWEEN 500 AND 10000),active INTEGER NOT NULL DEFAULT 0 CHECK(active IN (0,1)),updated_at TEXT NOT NULL DEFAULT (datetime('now','localtime')));
 CREATE TABLE IF NOT EXISTS shifts(id INTEGER PRIMARY KEY AUTOINCREMENT,user_key TEXT NOT NULL,user_name TEXT NOT NULL,opened_at TEXT NOT NULL,closed_at TEXT NOT NULL DEFAULT '',status TEXT NOT NULL DEFAULT 'open',sales_total REAL DEFAULT 0,cost_total REAL DEFAULT 0,profit_total REAL DEFAULT 0,profit_margin REAL DEFAULT 0,cash_total REAL DEFAULT 0,card_total REAL DEFAULT 0,discount_total REAL DEFAULT 0,sales_share REAL DEFAULT 0,order_count INTEGER DEFAULT 0,unit_count INTEGER DEFAULT 0,void_count INTEGER DEFAULT 0);
 )SQL";
 if(!execute(schema)){err=L"Database initialization failed: "+wide(lastError);close();return false;}
 // Optional migration for older databases; duplicate-column error is harmless.
 execute("ALTER TABLE products ADD COLUMN barcode TEXT DEFAULT ''");
 execute("ALTER TABLE products ADD COLUMN image_path TEXT DEFAULT ''");
 execute("ALTER TABLE products ADD COLUMN expiry_date TEXT NOT NULL DEFAULT ''");
 execute("ALTER TABLE invoices ADD COLUMN change_amount REAL DEFAULT 0");
 execute("ALTER TABLE invoices ADD COLUMN order_no TEXT NOT NULL DEFAULT ''");
 execute("ALTER TABLE users ADD COLUMN role TEXT NOT NULL DEFAULT 'user'");
 execute("ALTER TABLE invoices ADD COLUMN shift_id INTEGER NOT NULL DEFAULT 0");
 execute("ALTER TABLE invoices ADD COLUMN sale_status TEXT NOT NULL DEFAULT 'completed'");
 execute("ALTER TABLE invoices ADD COLUMN discount_code TEXT NOT NULL DEFAULT ''");
 execute("ALTER TABLE invoices ADD COLUMN discount_percent_bps INTEGER NOT NULL DEFAULT 0");
 if(!execute("CREATE UNIQUE INDEX IF NOT EXISTS one_open_shift_per_user ON shifts(user_key) WHERE status='open'; CREATE INDEX IF NOT EXISTS invoice_shift_status ON invoices(shift_id,sale_status); CREATE INDEX IF NOT EXISTS invoice_items_invoice ON invoice_items(invoice_id);")){
   err=L"Shift migration failed: "+wide(lastError);close();return false;
 }
 if(!execute(R"SQL(
 -- Keep historical accounts and their sales; only these four can sign in.
 BEGIN IMMEDIATE;
 INSERT OR IGNORE INTO users(key,display_name,password,role) VALUES
 ('Admin1','Admin 1','','admin'),('User1','User 1','','user'),
 ('User2','User 2','','user'),('User3','User 3','','user');
 UPDATE users SET role='admin' WHERE key='Admin1';
 UPDATE users SET role='user' WHERE key='User1';
 UPDATE users SET role='user' WHERE key IN ('User2','User3');
 INSERT OR IGNORE INTO settings(key,value) VALUES('account_roles_v1','0');
 UPDATE users SET display_name='Admin 1' WHERE key='Admin1' AND display_name IN ('Admin','User 1') AND (SELECT value FROM settings WHERE key='account_roles_v1')='0';
 UPDATE settings SET value='1' WHERE key='account_roles_v1';
 COMMIT;
 )SQL")){
   err=L"Account initialization failed: "+wide(lastError);execute("ROLLBACK");close();return false;
 }
 // Retain the old convention: positive stock was tracked, zero meant unlimited.
 if(execute("ALTER TABLE products ADD COLUMN stock_limited INTEGER NOT NULL DEFAULT 0"))
   execute("UPDATE products SET stock_limited=1 WHERE stock>0");
 lastError.clear();return true;
}
}
