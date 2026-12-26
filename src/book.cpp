#include "book.hpp"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>
#include <unzip.h>
#include <libxml/xmlreader.h>

namespace opds {
namespace {
bool fictionBook(const string& path) {
    auto reader=xmlReaderForFile(path.c_str(),nullptr,XML_PARSE_NONET|XML_PARSE_NOERROR|XML_PARSE_NOWARNING);
    if (!reader) return false;
    bool ok=false;
    int status;
    while ((status=xmlTextReaderRead(reader))==1) {
        if (xmlTextReaderNodeType(reader)==XML_READER_TYPE_DOCUMENT_TYPE) { ok=false; break; }
        if (xmlTextReaderDepth(reader)==0 && xmlTextReaderNodeType(reader)==XML_READER_TYPE_ELEMENT)
            ok=xmlStrEqual(xmlTextReaderConstLocalName(reader),BAD_CAST "FictionBook");
    }
    xmlFreeTextReader(reader);
    return ok && status==0;
}

// Verify CRCs while streaming, without unpacking archive paths onto the reader.
string archive(unzFile z) {
    bool fb=false, mime=false, container=false, package=false;
    unsigned long long bytes=0;
    int rc=unzGoToFirstFile(z);
    for (int count=0;rc==UNZ_OK;++count,rc=unzGoToNextFile(z)) {
        char name[1024]={};
        unz_file_info info{};
        if (count>=5000 || unzGetCurrentFileInfo(z,&info,name,sizeof(name),nullptr,0,nullptr,0)!=UNZ_OK
            || info.size_filename>=sizeof(name) || (info.flag&1)) return {};
        string n(name);
        if(n.empty() || n.front()=='/' || n.find("../")!=string::npos || n.find('\\')!=string::npos) return {};
        if (unzOpenCurrentFile(z)!=UNZ_OK) return {};
        char block[16384];
        string head;
        int got;
        unsigned long long size=0;
        while ((got=unzReadCurrentFile(z,block,sizeof(block)))>0) {
            bytes+=got;
            size+=got;
            if(bytes>256ull*1024*1024) {unzCloseCurrentFile(z); return {};}
            if(head.empty()) head.assign(block,got);
        }
        if (unzCloseCurrentFile(z)!=UNZ_OK || got<0 || size!=info.uncompressed_size) return {};
        if(n=="mimetype" && head=="application/epub+zip") mime=true;
        if(n=="META-INF/container.xml" && size) container=true;
        if(n.size()>4) {
            string ext=n.substr(n.size()-4);
            if(ext==".opf" && size) package=true;
            if((ext==".fb2" || ext==".FB2") && head.find("<FictionBook")!=string::npos) fb=true;
        }
    }
    if(rc!=UNZ_END_OF_LIST_OF_FILE) return {};
    if(mime && container && package) return ".epub";
    return fb ? ".fb2.zip" : "";
}
string base(const Entry& e,const string& dir) {
    const auto& link=e.fb2.empty()?e.epub:e.fb2;
    auto id=link.substr(0,3)=="/b/" ? link.substr(3,link.find('/',3)-3) : "";
    if(id.empty() || id.size()>18 || id.find_first_not_of("0123456789")!=string::npos)
        throw Failure("Нет подходящего формата книги.");
    string name=e.title;
    for(char& c:name) if((unsigned char)c<32 || strchr("/\\:*?\"<>|",c)) c=' ';
    if(name.size()>150) {
        size_t end=150;
        while((name[end]&0xc0)==0x80) --end;
        name.resize(end);
    }
    return dir+"/"+name+" ["+id+"]";
}
struct Temporary {
    string path;
    ~Temporary() {unlink(path.c_str());}
};
}
string formatOf(const string& path) {
    std::ifstream in(path,std::ios::binary);
    char sig[2];
    if(!in.read(sig,2)) return {};
    if(sig[0]!='P'||sig[1]!='K') return fictionBook(path)?".fb2":"";
    auto z=unzOpen64(path.c_str());
    if(!z) return {};
    auto format=archive(z);
    unzClose(z);
    return format;
}
string existing(const Entry& e,const string& dir) {
    auto stem=base(e,dir);
    for(auto ext:{".fb2.zip",".fb2",".epub"}) {
        struct stat st{};
        if(!stat((stem+ext).c_str(),&st) && S_ISREG(st.st_mode) && st.st_size>0) return stem+ext;
    }
    return {};
}
string download(const Entry& e,const string& dir,Progress& p,Fetch fetch) {
    auto saved=existing(e,dir);
    if(!saved.empty()) return saved;
    if(mkdir(dir.c_str(),0755) && errno!=EEXIST) throw Failure("Не удалось создать папку для книг.");
    const auto stem=base(e,dir);
    for(const string& url:{e.fb2,e.epub}) {
        if(url.empty()) continue;
        p.resetTransfer();
        Temporary tmp{stem+".part"};
        FILE* file=fopen(tmp.path.c_str(),"wb");
        if(!file) throw Failure("Не удалось создать файл. Проверьте свободное место.");
        try {fetch(url,p,file);}
        catch(const Failure& err) {
            fclose(file);
            if(err.unavailable && url==e.fb2 && !e.epub.empty()) continue;
            throw;
        } catch(...) {fclose(file);throw;}
        if(fclose(file)) throw Failure("Не удалось записать книгу. Проверьте свободное место.");
        p.checking=true;
        auto ext=formatOf(tmp.path);
        if(p.cancel) throw Failure("Загрузка отменена.");
        if(ext.empty()) continue;
        auto path=stem+ext;
        if(!access(path.c_str(),F_OK) || rename(tmp.path.c_str(),path.c_str()))
            throw Failure("Не удалось сохранить книгу.");
        return path;
    }
    throw Failure("Каталог не прислал книгу в подходящем формате.");
}
}
