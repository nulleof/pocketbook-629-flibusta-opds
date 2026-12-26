// Simulate button taps using the genuine ARM header, without network or a device.
#include "catalog.hpp"
#include <cassert>
#include <cstring>
#include <fstream>
#include <iostream>
#include <inkview.h>

namespace {
using std::string;
struct Label {string text;int x,y;};
std::vector<Label> screen;
iv_handler handler;
iv_timerproc timer;
bool opened=false,registered=false,offline=false;
string phrase;
int requests=0;
void pump() {
    int count=0;
    while(timer) {
        assert(++count<3000);
        auto cb=timer;
        timer=nullptr;
        cb();
        usleep(2000);
    }
}
void tap(string label) {
    for(auto line:screen) if(line.text==label) {
        handler(EVT_POINTERUP,line.x,line.y);
        pump();
        return;
    }
    std::cerr<<"Missing: "<<label<<std::endl;
    for(auto line:screen) std::cerr<<line.text<<std::endl;
    abort();
}
}

namespace opds {
void initNetwork() {}
string get(const string& path,Progress&,FILE* out) {
    ++requests;
    if(offline) throw Failure("Нет сети");
    if(out) {
        assert(path=="/b/1/fb2/opds");
        std::ifstream in("build/test.fb2.zip",std::ios::binary);
        string body(std::istreambuf_iterator<char>(in),{});
        assert(fwrite(body.data(),1,body.size(),out)==body.size());
        return {};
    }
    if(path.find("searchType=authors")!=string::npos)
        return R"(<feed><entry><title>Толстой Лев Николаевич</title><link href="/opds/author/7171"/></entry></feed>)";
    string xml="<feed>";
    for(int i=1;i<=9;++i)
        xml+="<entry><title>Книга "+std::to_string(i)+R"(</title><author><name>Лев Толстой</name></author>
          <content>Описание</content><link href="/b/1/fb2/opds" rel="http://opds-spec.org/acquisition" type="application/fb2+zip"/></entry>)";
    return xml+"</feed>";
}
}
void InkViewMain(iv_handler cb) {
    handler=cb;
    const char* file="build/ui-books/Книга 6 [1].fb2.zip";
    unlink(file);
    handler(EVT_INIT,0,0);
    handler(EVT_SHOW,0,0);
    phrase="Лев Толстой";
    tap("Найти по автору");
    tap("Толстой Лев Николаевич");
    tap("Ещё");
    tap("Книга 6");
    tap("Скачать книгу");
    assert(registered);
    tap("Читать сейчас");
    assert(opened);
    int before=requests;
    tap("Найти ещё книги");
    tap("Книга 6");
    tap("Читать сейчас");
    assert(requests==before);
    tap("Назад");
    tap("Предыдущие");
    tap("Новый поиск");
    phrase="Война и мир";
    offline=true;
    tap("Найти по названию");
    offline=false;
    tap("Повторить");
    tap("Книга 1");
    tap("Назад");
    tap("Новый поиск");
    handler(EVT_EXIT,0,0);
    unlink(file);
    std::cout<<"ARM UI interaction OK\n";
}
void SetOrientation(int) {}
int ScreenWidth(){return 758;}
int ScreenHeight(){return 1024;}
void ClearScreen(){screen.clear();}
void CloseApp(){}
void FullUpdate(){}
void PartialUpdateBW(int,int,int,int){}
void FillArea(int,int,int,int,int){}
void DrawRect(int,int,int,int,int){}
void ClearTimer(iv_timerproc){timer=nullptr;}
void SetHardTimer(const char*,iv_timerproc proc,int){timer=proc;}
char* iv_get_default_font(FONT_TYPE){return nullptr;}
ifont* OpenFont(const char*,int,int){return nullptr;}
void CloseFont(ifont*){}
void SetFont(const ifont*,int){}
char* DrawTextRect(int x,int y,int w,int h,const char* s,int) {
    assert(x>=0 && y>=0 && w>0 && h>0 && x+w<=758 && y+h<=1024);
    screen.push_back({s,x+w/2,y+h/2});
    return nullptr;
}
int QueryNetwork(){return NET_CONNECTED;}
int NetConnect(const char*){return 0;}
void BookReady(const char* file){registered=access(file,F_OK)==0;}
int OpenBook(const char* file,const char*,int){opened=access(file,F_OK)==0;return 0;}
void OpenKeyboard(const char*,char* buf,int cap,int,iv_keyboardhandler cb) {
    assert(phrase.size()<size_t(cap));
    strcpy(buf,phrase.c_str());
    cb(buf);
}
