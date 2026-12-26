#include "catalog.hpp"
#include <algorithm>
#include <libxml/HTMLparser.h>
#include <libxml/tree.h>
#include <memory>
#include <sstream>

namespace opds {
namespace {
using std::vector;
using Doc=std::unique_ptr<xmlDoc,decltype(&xmlFreeDoc)>;
bool named(xmlNode* node,const char* name) {
    return node->type==XML_ELEMENT_NODE && xmlStrEqual(node->name,BAD_CAST name);
}
string take(xmlChar* s) {
    if(!s) return {};
    string result(reinterpret_cast<char*>(s));
    xmlFree(s);
    return result;
}
string attr(xmlNode* n,const char* name) {return take(xmlGetProp(n,BAD_CAST name));}
string field(xmlNode* n,const char* name) {
    for(auto c=n->children;c;c=c->next)
        if(named(c,name)) return take(xmlNodeGetContent(c));
    return {};
}
string join(const string& a,const string& b,const char* sep=" ") {
    return a.empty()?b:b.empty()?a:a+sep+b;
}
string clean(const string& text) {
    std::istringstream input(text);
    string out,part;
    while(input>>part) {
        if(!out.empty()) out+=' ';
        out+=part;
    }
    return out;
}
string annotation(string raw) {
    if(raw.find('<')==string::npos && raw.find('&')==string::npos) return clean(raw);
    Doc doc(htmlReadMemory(raw.data(),raw.size(),nullptr,"UTF-8",
             HTML_PARSE_NONET|HTML_PARSE_NOERROR|HTML_PARSE_NOWARNING|HTML_PARSE_RECOVER),xmlFreeDoc);
    if(!doc || !xmlDocGetRootElement(doc.get())) return {};
    string result;
    std::function<void(xmlNode*)> walk=[&](xmlNode* n){
        for(;n;n=n->next) {
            if(n->type==XML_TEXT_NODE) result+=reinterpret_cast<char*>(n->content);
            else if(!named(n,"style") && !named(n,"script")) walk(n->children);
            if(named(n,"p") || named(n,"br") || named(n,"div")) result+=' ';
        }
    };
    walk(xmlDocGetRootElement(doc.get()));
    return clean(result);
}
string local(string path) {
    for(string host:{"https://flibusta.is/","http://flibusta.is/"})
        if(path.find(host)==0) return path.substr(host.size()-1);
    return path;
}
string encode(const string& s) {
    string out;
    const char* hex="0123456789ABCDEF";
    for(unsigned char c:s) {
        if(isalnum(c) || c=='-' || c=='.' || c=='_') out+=char(c);
        else {out+='%';out+=hex[c>>4];out+=hex[c&15];}
    }
    return out;
}
// Fold the Russian alphabet without relying on installed locales.
string fold(string s) {
    for(size_t i=0;i<s.size();++i) {
        unsigned char a=s[i];
        if(a<128) {s[i]=char(tolower(a));continue;}
        if(i+1==s.size() || (a!=0xd0 && a!=0xd1)) continue;
        unsigned char b=s[i+1];
        if((a==0xd0 && b==0x81) || (a==0xd1 && b==0x91)) {s[i]=char(0xd0);s[i+1]=char(0xb5);}
        else if(a==0xd0 && b>=0x90 && b<=0xaf) {
            s[i]=char(b<0xa0 ? 0xd0 : 0xd1);
            s[i+1]=char(b<0xa0 ? b+32 : b-32);
        }
        ++i;
    }
    return s;
}
int match(const Entry& row,const vector<string>& terms) {
    auto title=" "+fold(row.title)+" ";
    int score=0;
    for(const auto& term:terms) {
        if(title.find(term)==string::npos) return -1;
        if(title.find(" "+term+" ")!=string::npos) ++score;
    }
    return score;
}
}
Page parse(const string& xml,bool authors) {
    if(xml.size()>6*1024*1024 || xml.find("<!DOCTYPE")!=string::npos)
        throw Failure("Некорректный ответ каталога.");
    Doc doc(xmlReadMemory(xml.data(),xml.size(),nullptr,"UTF-8",
            XML_PARSE_NONET|XML_PARSE_NOERROR|XML_PARSE_NOWARNING),xmlFreeDoc);
    xmlNode* root=doc?xmlDocGetRootElement(doc.get()):nullptr;
    if(!root || !named(root,"feed")) throw Failure("Не удалось прочитать ответ каталога.");
    Page page;
    for(auto n=root->children;n;n=n->next) {
        if(named(n,"link") && attr(n,"rel")=="next") {
            auto path=local(attr(n,"href"));
            if(path.find("/opds/")==0) page.next=path;
        }
        if(!named(n,"entry")) continue;
        Entry row;
        row.title=clean(field(n,"title"));
        string genre;
        for(auto c=n->children;c;c=c->next) {
            if(named(c,"author")) row.subtitle=join(row.subtitle,field(c,"name"),", ");
            if(named(c,"category") && genre.empty()) genre=attr(c,"label");
            if(!named(c,"link")) continue;
            auto path=local(attr(c,"href"));
            if(authors && path.find("/opds/author/")==0 && path.size()>13 &&
                path.find_first_not_of("0123456789",13)==string::npos) row.authorPath=path;
            if(path.find("/b/")!=0 || attr(c,"rel").find("/acquisition")==string::npos) continue;
            auto type=attr(c,"type");
            if(type.find("fb2")!=string::npos || type.find("fictionbook")!=string::npos) row.fb2=path;
            if(type.find("epub")!=string::npos) row.epub=path;
        }
        if(row.title.empty()) continue;
        if(authors) {
            if(row.authorPath.empty()) continue;
            row.subtitle=clean(field(n,"content"));
        } else {
            auto content=field(n,"content");
            if(content.empty()) content=field(n,"summary");
            auto lang=field(n,"language");
            if(lang=="ru") lang="Русский";
            row.description=join(join(genre,lang," · "),annotation(content),"\n\n");
        }
        page.rows.push_back(std::move(row));
    }
    return page;
}
Search Search::start(const string& text,bool byAuthor) {
    Search q;
    q.label=clean(text);
    q.authors=byAuthor;
    if(q.label.empty()) throw Failure("Введите текст для поиска.");
    const string base="/opds/search?searchType=";
    if(!byAuthor) q.links.push_back(base+"books&searchTerm="+encode(q.label));
    else {
        std::istringstream input(q.label);
        string word;
        while(input>>word) {
            auto key=fold(word);
            if(std::find(q.words.begin(),q.words.end(),key)!=q.words.end()) continue;
            if(q.words.size()==5) throw Failure("Укажите имя и фамилию автора.");
            q.words.push_back(key);
            q.links.push_back(base+"authors&searchTerm="+encode(word));
        }
    }
    return q;
}
Search Search::by(const Entry& author) {
    Search q;
    q.label=author.title;
    q.links.push_back(author.authorPath+"/alphabet");
    return q;
}
void Search::more(Progress& progress, Fetch fetch) {
    // Each term has its own cursor. Merge by author link, never intersect pages.
    vector<string> next;
    size_t before=rows.size();
    warning.clear();
    for(const auto& path:links) {
        if(progress.cancel) throw Failure("Поиск отменён.");
        if(visited.count(path)) continue;
        try {
            Page page;
            try {
                page=parse(fetch(path,progress,nullptr),authors);
            } catch(const Failure&) {
                // Some large author feeds time out in alphabetical order.
                if(progress.cancel || path.size()<9 || path.compare(path.size()-9,9,"/alphabet")!=0)
                    throw;
                page=parse(fetch(path.substr(0,path.size()-9)+"/time",progress,nullptr),false);
            }
            visited.insert(path);
            for(auto& row:page.rows) {
                if(authors && (match(row,words)<0 || !seen.insert(row.authorPath).second)) continue;
                rows.push_back(std::move(row));
            }
            if(!page.next.empty() && !visited.count(page.next)) next.push_back(page.next);
        } catch(const Failure& e) {
            if(progress.cancel) throw;
            warning=e.what();
            next.push_back(path);
        }
    }
    links=std::move(next);
    if(rows.size()==before && !warning.empty()) throw Failure(warning);
    if(authors) std::stable_sort(rows.begin()+before,rows.end(),[&](const Entry& a,const Entry& b) {
        return match(a,words)>match(b,words);
    });
}
}
