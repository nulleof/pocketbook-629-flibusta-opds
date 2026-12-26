#include "catalog.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <unistd.h>
using namespace opds;

static string readFile(string path) {
    std::ifstream in(path,std::ios::binary);
    return string(std::istreambuf_iterator<char>(in),{});
}
static void checkSearch() {
    const string feed=R"(<feed xmlns="http://www.w3.org/2005/Atom">
        <link rel="next" href="/opds/more?a=1&amp;b=2"/>
        <entry><title>Толстой Лев Николаевич</title><link href="/opds/author/7171"/></entry>
        <entry><title>Толстой Алексей</title><link href="/opds/author/99"/></entry>
        <entry><title>Толстой Лев Львович</title><link href="/opds/author/202642"/></entry>
        </feed>)";
    Progress p;
    for (string text:{"Лев Толстой","ТОЛСТОЙ лев"}) {
        Search q=Search::start(text,true);
        auto first=q.links.front();
        q.more(p,[&](string url,Progress&,FILE*){ return url==first?feed:string("<feed/>"); });
        assert(q.rows.size()==2 && q.links.at(0)=="/opds/more?a=1&b=2");
        q.more(p,[&](string,Progress&,FILE*){return feed;});
        assert(q.links.empty() && q.rows.size()==2);
        assert(Search::by(q.rows[0]).links.at(0)=="/opds/author/7171/alphabet");
    }
    auto b=parse(R"(<feed><entry><title>Пример</title><author><name>Автор</name></author>
       <link rel="http://opds-spec.org/acquisition" href="/b/12/fb2/opds" type="application/fb2+zip"/>
       <content>&lt;p&gt;Текст&lt;/p&gt;</content></entry></feed>)",false);
    assert(b.rows.at(0).fb2=="/b/12/fb2/opds" && b.rows[0].description=="Текст");
    try {parse("<html/>",false);assert(false);}catch(const Failure&){}
    assert(parse("<feed/>",true).rows.empty());
    Entry author;
    author.authorPath="/opds/author/7171";
    auto query=Search::by(author);
    query.more(p,[](string url,Progress&,FILE*) {
        if(url=="/opds/author/7171/alphabet") throw Failure("timeout");
        assert(url=="/opds/author/7171/time");
        return string("<feed><entry><title>Книга</title></entry></feed>");
    });
    assert(query.rows.at(0).title=="Книга");
    std::cout<<"Search OK\n";
}
static void live() {
    Progress p;
    for(string text:{"Лев Толстой","Толстой Лев","Толстой","Лев","Война и мир"}) {
        Search q=Search::start(text,text!="Война и мир");
        q.more(p);
        std::cout<<text<<" "<<q.rows.size()<<" results, "<<q.links.size()<<" cursors. "<<q.warning<<std::endl;
        assert(!q.rows.empty());
        if(q.authors && q.words.size()==2) assert(q.seen.count("/opds/author/7171") && q.seen.count("/opds/author/202642"));
        if(text=="Толстой") {
            size_t prev=q.rows.size();
            q.more(p);
            assert(q.rows.size()>prev);
        }
        if(!q.authors) assert(!q.rows.front().fb2.empty() && !q.rows.front().epub.empty());
    }
    Entry tolstoy;
    tolstoy.authorPath="/opds/author/7171";
    auto q=Search::by(tolstoy);
    q.more(p);
    assert(!q.rows.empty());
    std::cout<<"Books by author: "<<q.rows.size()<<std::endl;
}
static void checkClassic() {
    // Two L. Tolstoy works. Discard both test files.
    Progress p;
    Entry classic{"Трилогия",{}, {}, {}, "/b/861050/fb2/opds","/b/861050/epub/opds"};
    char tmp[]="build/classic-XXXXXX";
    assert(mkdtemp(tmp));
    for (string format: {".fb2.zip",".epub"}) {
        string path=download(classic,tmp,p);
        auto actual=formatOf(path);
        std::cout<<"Received "<<actual<<std::endl;
        unlink(path.c_str());
        assert(actual==format || (actual==".fb2" && format==".fb2.zip"));
        classic.fb2.clear();
        classic.epub="/b/170124/epub/opds"; // После бала
    }
    assert(rmdir(tmp)==0);
}
int main(int argc,char** argv) {
    initNetwork();
    checkSearch();
    if(argc>1) {
        try {
            if(string(argv[1])=="--classic") checkClassic();
            else live();
        } catch(const Failure& err) {
            std::cerr<<err.what()<<std::endl;
            return 1;
        }
    }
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
