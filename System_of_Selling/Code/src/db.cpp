#include "db.h"
#include <windows.h>
#include <shlobj.h>
#include <objbase.h>
#include <filesystem>
#include <cstdlib>
#include <sstream>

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
 CREATE TABLE IF NOT EXISTS products(id INTEGER PRIMARY KEY AUTOINCREMENT,name TEXT NOT NULL,price REAL NOT NULL DEFAULT 0,wholesale_price REAL NOT NULL DEFAULT 0,cost_price REAL NOT NULL DEFAULT 0,stock INTEGER NOT NULL DEFAULT 0,category TEXT DEFAULT '',image BLOB,image_path TEXT DEFAULT '',barcode TEXT DEFAULT '',stock_limited INTEGER NOT NULL DEFAULT 0);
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
 BEGIN IMMEDIATE;
 INSERT OR IGNORE INTO users(key,display_name,password,role) VALUES
 ('Admin1','Admin 1','','admin'),('Admin2','Admin 2','','admin'),('Admin3','Admin 3','','admin'),
 ('User1','User 1','','user'),('User2','User 2','','user'),('User3','User 3','','user');
 UPDATE users SET role='admin' WHERE key IN ('Admin1','Admin2','Admin3');
 UPDATE users SET role='user' WHERE key IN ('User1','User2','User3');
 INSERT OR IGNORE INTO settings(key,value) VALUES('account_roles_v1','0');
 UPDATE users SET display_name='Admin 1' WHERE key='Admin1' AND display_name IN ('Admin','User 1') AND (SELECT value FROM settings WHERE key='account_roles_v1')='0';
 UPDATE users SET display_name='Admin 2' WHERE key='Admin2' AND display_name IN ('User 1','User 2') AND (SELECT value FROM settings WHERE key='account_roles_v1')='0';
 UPDATE users SET display_name='Admin 3' WHERE key='Admin3' AND display_name IN ('User 2','User 3') AND (SELECT value FROM settings WHERE key='account_roles_v1')='0';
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
