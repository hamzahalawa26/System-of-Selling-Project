#pragma once
#include "db.h"
namespace Reports {
struct Stats {double sales=0,cost=0,profit=0,margin=0,cash=0,card=0,discount=0,share=0;int orders=0,units=0,voids=0;};
bool summarize(const std::string &predicate,Stats &out);
bool shiftStats(long long id,const std::string &day,Stats &out);
bool beginShift(const std::string &key,const std::string &name,const std::string &stamp,long long &id,std::string &error);
bool closeShift(long long id,const std::string &key,const std::string &stamp,Stats &out,std::string &error);
bool voidSale(long long invoiceId,std::string &error);
bool loadShift(long long id,Row &row,Stats &out);
Row bestSeller(const std::string &day);
}
