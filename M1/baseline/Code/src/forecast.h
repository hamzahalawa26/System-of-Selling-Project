#pragma once
#include <string>
#include <vector>
namespace Forecast {
constexpr int horizon=7,minimumDays=35,lookbackDays=90;
enum class Status {insufficient,invalid,ready};
struct Prediction {
 Status status=Status::insufficient;int historyDays=0;
 bool modelAvailable=false,usesModel=false;
 double units=0,modelMae=0,baselineMae=0;
};
struct Product {
 std::string id,name;bool stockLimited=false;double stock=0,reorder=0;
 Prediction prediction;
};
struct Report {
 std::string trainingStart,trainingEnd,forecastStart,forecastEnd;
 int eligible=0,modelsSelected=0;std::vector<Product> products;
};
// A real fitted ridge-regression model, checked against seasonal naive sales.
// The final seven observations are held out before refitting the chosen model.
Prediction predict(const std::vector<double> &dailyUnits,const std::string &firstDay);
// Read-only: never modifies sales, stock, settings or the database schema.
bool analyze(const std::string &today,Report &report,std::string &error);
// Explicitly labelled teaching example; no database reads or writes.
bool demo(const std::string &today,Report &report,std::string &error);
}
