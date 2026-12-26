#pragma once
#include "book.hpp"
#include <set>

namespace opds {
struct Page {
    std::vector<Entry> rows;
    string next;
};
Page parse(const string& xml, bool authors);
struct Search {
    bool authors=false;
    string label;
    std::vector<string> words, links;
    std::set<string> seen, visited;
    std::vector<Entry> rows;
    string warning;
    static Search start(const string& text,bool byAuthor);
    static Search by(const Entry& author);
    void more(Progress&,Fetch fetch=get);
};
}
