#include "book.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <unistd.h>
using namespace opds;

static string readFile(string path) {
    std::ifstream in(path,std::ios::binary);
    return string(std::istreambuf_iterator<char>(in),{});
}
int main() {
    initNetwork();
    for(string ext:{".fb2",".fb2.zip",".epub"}) assert(formatOf("build/test"+ext)==ext);
    assert(formatOf("build/broken.zip").empty());
    Entry e{"Книга: /одна",{}, {}, {}, "/b/777/fb2/opds","/b/777/epub/opds"};
    char tmp[]="build/check-XXXXXX";
    assert(mkdtemp(tmp));
    Progress p;
    int calls=0;
    string data=readFile("build/test.fb2.zip");
    Fetch send=[&](const string& url,Progress&,FILE* f) {
        ++calls;
        if(data.empty() && url==e.fb2) throw Failure("404",true);
        string body=data.empty()?readFile("build/test.epub"):data;
        assert(fwrite(body.data(),1,body.size(),f)==body.size());
        return string();
    };
    auto path=download(e,tmp,p,send);
    assert(calls==1 && formatOf(path)==".fb2.zip");
    assert(download(e,tmp,p,send)==path && calls==1);
    unlink(path.c_str());
    data.clear();
    path=download(e,tmp,p,send);
    assert(calls==3 && formatOf(path)==".epub");
    unlink(path.c_str());
    data="<html>bad</html>";
    try {download(e,tmp,p,send);assert(false);} catch(const Failure&){}
    assert(existing(e,tmp).empty() && rmdir(tmp)==0);
    std::cout<<"Downloads OK\n";
}
