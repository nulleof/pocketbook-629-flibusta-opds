#pragma once
#include "http.hpp"
#include <functional>
#include <vector>

namespace opds {
struct Entry {
    string title, subtitle, description, authorPath, fb2, epub;
};
using Fetch = std::function<string(const string&,Progress&,FILE*)>;
string existing(const Entry&,const string& dir);
string download(const Entry&,const string& dir,Progress&,Fetch fetch=get);
string formatOf(const string& path);
}
