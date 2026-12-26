// Simulate button taps using the genuine ARM header, without network or a device.
#include "catalog.hpp"
#include "indexer.hpp"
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
bool offline=false,disabled=false;
int panel=0,fbOffset=0,orientation=0,scans=0;
std::atomic<bool> sawBytes{false},sawPercent{false};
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
bool has(const string& label) {
    for(auto& line:screen) if(line.text==label) return true;
    return false;
}
}

namespace indexer {
bool request(){++scans;return true;}
int run(){abort();}
}

namespace opds {
void initNetwork() {}
string get(const string& path,Progress& progress,FILE* out) {
    ++requests;
    if(offline) throw Failure("Нет сети");
    if(out) {
        assert(path=="/b/1/fb2/opds");
        progress.bytes=2048;
        for(int i=0;i<500 && !sawBytes;++i) usleep(2000);
        assert(sawBytes);
        progress.total=4096;
        for(int i=0;i<500 && !sawPercent;++i) usleep(2000);
        assert(sawPercent);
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
    for(int i:{1,7,8}) unlink(("build/ui-books/Книга "+std::to_string(i)+" [1].fb2.zip").c_str());
    handler(EVT_INIT,0,0);
    handler(EVT_SHOW,0,0);
    assert(disabled);
    panel=80;
    handler(EVT_FOREGROUND,0,0);
    pump();
    tap("Найти по автору");
    for(auto key:{"ё","Стереть","л","е","в","Пробел","т","о","л","с","т","о","й"}) tap(key);
    assert(screen.back().text=="лев толстой|");
    tap("Найти");
    tap("Толстой Лев Николаевич");
    tap("Ещё");
    const string first=screen.at(2).text;
    tap("Книга 6");
    tap("Скачать книгу");
    assert(sawBytes && sawPercent);
    assert(!has("Читать сейчас") && scans==0);
    int before=requests;
    tap("Назад к книгам автора");
    assert(has("Книга 6") && !has("Книга 1") && screen.at(2).text==first);
    tap("Книга 6");
    assert(has("Уже скачана") && !has("Читать сейчас"));
    tap("Назад");
    assert(requests==before && scans==0);
    tap("Книга 7");
    tap("Скачать книгу");
    assert(scans==0);
    handler(EVT_BACKGROUND,0,0);
    assert(scans==1);
    disabled=false;
    panel=0;
    orientation=1;
    handler(EVT_FOREGROUND,0,0);
    // Simulate firmware restoring the previous panel after EVT_FOREGROUND.
    disabled=false;
    fbOffset=96;
    pump();
    assert(disabled && orientation==0);
    tap("Назад к книгам автора");
    assert(has("Книга 7") && !has("Книга 1"));
    tap("Книга 8");
    tap("Скачать книгу");
    handler(EVT_REPAINT,0,0);
    assert(has("Назад к книгам автора") && has("На главный экран"));
    tap("На главный экран");
    assert(has("Найти по автору") && has("Найти по названию") && scans==1);
    fbOffset=0;
    handler(EVT_SHOW,0,0);
    offline=true;
    tap("Найти по названию");
    for(auto key:{"ABC","e","m","p","i","r","e","Пробел","v","123","1","Стереть"}) tap(key);
    assert(screen.back().text=="empire v|");
    tap("Найти");
    offline=false;
    tap("Повторить");
    tap("Книга 1");
    tap("Скачать книгу");
    assert(!has("Назад к книгам автора"));
    before=requests;
    tap("Назад к результатам");
    assert(requests==before && has("Книга 1"));
    tap("Назад");
    tap("Очистить");
    tap("Назад");
    tap("Найти по названию");
    tap("я");
    tap("Найти");
    tap("Новый поиск");
    handler(EVT_EXIT,0,0);
    assert(scans==2);
    unlink(file);
    for(int i:{1,7,8}) unlink(("build/ui-books/Книга "+std::to_string(i)+" [1].fb2.zip").c_str());
    std::cout<<"ARM UI interaction OK\n";
}
void SetOrientation(int n) {orientation=n;}
int GetOrientation(){return orientation;}
void SetPanelType(int type){disabled=type==PANEL_DISABLED;}
int PanelHeight(){return panel;}
int PanelHeightFBOffset(){return fbOffset;}
int StringWidth(const char* s){return strlen(s)*15;}
int ScreenWidth(){return 758;}
int ScreenHeight(){return 1024;}
void ClearScreen(){screen.clear();}
void CloseApp(){}
void FullUpdate(){}
void bounds(int x,int y,int w,int h) {
    assert(disabled && x>=0 && y>=0 && w>0 && h>0 && x+w<=758 && y+h<=1024-std::max(panel,fbOffset));
}
void PartialUpdateBW(int x,int y,int w,int h){bounds(x,y,w,h);}
void FillArea(int x,int y,int w,int h,int){bounds(x,y,w,h);}
void DrawRect(int x,int y,int w,int h,int){bounds(x,y,w,h);}
void ClearTimer(iv_timerproc cb){if(timer==cb) timer=nullptr;}
void SetHardTimer(const char*,iv_timerproc proc,int){timer=proc;}
char* iv_get_default_font(FONT_TYPE){return nullptr;}
ifont* OpenFont(const char*,int,int){return nullptr;}
void CloseFont(ifont*){}
void SetFont(const ifont*,int){}
char* DrawTextRect(int x,int y,int w,int h,const char* s,int) {
    bounds(x,y,w,h);
    if(string(s)=="Получено 2 КБ") sawBytes=true;
    if(string(s)=="50 %") sawPercent=true;
    screen.push_back({s,x+w/2,y+h/2});
    return nullptr;
}
int QueryNetwork(){return NET_CONNECTED;}
int NetConnect(const char*){return 0;}
