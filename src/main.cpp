#include "catalog.hpp"
#include "indexer.hpp"
#include <algorithm>
#include <chrono>
#include <functional>
#include <map>
#include <thread>
#include <unistd.h>
#include <inkview.h>

// This optional SDK symbol is not available on all PocketBook firmwares.
#pragma weak PanelHeightFBOffset

namespace {
using namespace opds;
using std::vector;
using Action=std::function<void()>;
#ifdef UI_TEST
const string library="build/ui-books";
#else
const string library="/mnt/ext1/Books";
#endif
enum class View { Home, Input, List, Details, Saved };
enum class Task { Search, More, Download };
struct List {
    Search query;
    size_t top=0;
    vector<size_t> previous;
};
struct Target {
    int x,y,w,h;
    Action action;
};
View view=View::Home;
vector<Target> targets;
vector<List> history;
std::map<int,ifont*> fonts;
Entry book;
string saved;
string input;
enum class Layout { Russian, Latin, Symbols };
Layout layout=Layout::Russian;
bool visible=true;
bool pendingScan=false;
bool byAuthor=false;
int width,height,margin,bar,rows;
size_t offset=0;
vector<size_t> offsets;
Action prevPage,nextPage;
struct Job {
    bool active=false;
    Task task=Task::Search;
    Search query;
    string path,problem;
    Progress progress;
    std::thread worker;
    std::atomic<bool> done{false};
    int waits=0;
} job;
string errorText;
Action retry;
using Clock=std::chrono::steady_clock;
Clock::time_point started;
int lastSecond=-1, lastStep=-1;

void draw();
void showProgress(bool full);
void back();
void poll();
void start(Task task,Search query={});
void home() {
    history.clear();
    book={};
    input.clear();
    saved.clear();
    errorText.clear();
    retry={};
    view=View::Home;
    draw();
}
void keyboard(bool author) {
    byAuthor=author;
    layout=Layout::Russian;
    input.clear();
    view=View::Input;
    draw();
}
void flushDownloads() {
    // scanner.app can take the screen and input focus. Start it only after
    // BookFinder has left the foreground, including for late downloads.
    if(!visible && pendingScan && indexer::request()) pendingScan=false;
}
void runJob() {
    try {
        if(job.task==Task::Download) job.path=download(book,library,job.progress);
        else job.query.more(job.progress);
    } catch(const std::exception& e) {job.problem=e.what();}
    catch(...) {job.problem="Произошла ошибка. Попробуйте ещё раз.";}
    job.done=true;
}
void start(Task task,Search query) {
    if(job.active) return;
    errorText.clear();
    retry={};
    job.task=task;
    job.query=std::move(query);
    job.problem.clear();
    job.active=true;
    job.done=false;
    job.progress.cancel=false;
    job.progress.resetTransfer();
    job.waits=0;
    started=Clock::now();
    lastSecond=lastStep=-1;
    draw();
    if(!(QueryNetwork() & NET_CONNECTED)) NetConnect(nullptr);
    SetHardTimer("bookfinder",poll,100);
}
void poll() {
    if(!job.active) return;
    if(!job.worker.joinable()) {
        if(job.progress.cancel) {job.active=false;draw();return;}
        if(QueryNetwork() & NET_CONNECTED) {
            try {job.worker=std::thread(runJob);}
            catch(...) {job.problem="Не удалось начать загрузку.";job.done=true;}
        } else if(++job.waits>=75) {
            job.problem="Нет подключения к Wi-Fi. Проверьте сеть и повторите попытку.";
            job.done=true;
        }
    }
    if(!job.done) {
        if(visible && job.task==Task::Download) showProgress(false);
        SetHardTimer("bookfinder",poll,220);
        return;
    }
    if(job.worker.joinable()) job.worker.join();
    job.active=false;
    if(job.progress.cancel && (job.task!=Task::Download || !job.problem.empty())) {draw();return;}
    if(!job.problem.empty()) {
        errorText=job.problem;
        retry=[](){start(job.task,std::move(job.query));};
    } else if(job.task==Task::Download) {
        saved=job.path;
        pendingScan=true;
        view=View::Saved;
        if(!visible) flushDownloads();
    } else {
        if(job.task==Task::More) {
            List& list=history.back();
            size_t end=list.query.rows.size();
            if(job.query.rows.size()>end) {
                if(end) list.previous.push_back(list.top);
                list.top=end;
            }
            else if(job.query.links.empty()) job.query.warning="Других совпадений нет.";
            else job.query.warning="Нет совпадений на этой странице.";
            list.query=std::move(job.query);
        } else {
            if(view==View::List && job.query.authors==history.back().query.authors) history.pop_back();
            history.push_back({std::move(job.query),0,{}});
        }
        view=View::List;
    }
    draw();
}
void back() {
    if(job.active) {job.progress.cancel=true;draw();return;}
    if(!errorText.empty()) {errorText.clear();retry={};}
    else if(view==View::Home) {CloseApp();return;}
    else if(view==View::Input) view=View::Home;
    else if(view==View::List) {
        history.pop_back();
        if(history.empty()) view=View::Input;
    } else view=View::List;
    draw();
}

int unit(int v) {return std::max(1,v*width/758);}
void setFont(int px,bool bold=false) {
    int key=bold?-px:px;
    if(!fonts.count(key)) fonts[key]=OpenFont(bold?DEFAULTFONTB:DEFAULTFONT,unit(px),1);
    SetFont(fonts[key],BLACK);
}
void text(int x,int y,int w,int h,const string& s,int px,bool bold=false,
                 int align=ALIGN_LEFT|VALIGN_MIDDLE|DOTS,bool white=false) {
    setFont(px,bold);
    if(white) SetFont(fonts[-px],WHITE);
    DrawTextRect(x,y,w,h,s.c_str(),align);
}
void center(int y,int h,const string& s,int px,bool bold=false) {
    text(margin,y,width-2*margin,h,s,px,bold,ALIGN_CENTER|VALIGN_MIDDLE|DOTS);
}
string sizeText(unsigned n) {
    if(n<1024) return std::to_string(n)+" Б";
    if(n<1024*1024) return std::to_string(n/1024)+" КБ";
    unsigned tenths=n*10u/(1024*1024);
    return std::to_string(tenths/10)+","+std::to_string(tenths%10)+" МБ";
}
void showProgress(bool full) {
    auto& p=job.progress;
    int seconds=std::chrono::duration_cast<std::chrono::seconds>(Clock::now()-started).count();
    unsigned bytes=p.bytes, total=p.total;
    int pct=total?std::min(100,int(100.0*bytes/total)):0;
    int step=p.cancel?23:p.checking?22:!bytes?-1:total?pct/5:21;
    if(!full && seconds==lastSecond && step==lastStep) return;
    lastSecond=seconds;
    lastStep=step;
    int y=height*38/100,w=width-2*margin,h=unit(42);
    FillArea(margin,y,w,bar*2+h,WHITE);
    string label;
    if(p.cancel) label="Отменяем…";
    else if(p.checking) label="Проверяем файл…";
    else if(!bytes) label=job.worker.joinable()?"Ждём ответ каталога…":"Подключаемся…";
    else label=total?std::to_string(pct)+" %":"Получено "+sizeText(bytes);
    center(y,bar,label,36,true);
    for(int i=0;i<unit(3);i++) DrawRect(margin+i,y+bar+i,w-2*i,h-2*i,BLACK);
    int inset=unit(7),inner=w-2*inset;
    if(total || p.checking) {
        int filled=p.checking?inner:inner*pct/100;
        if(filled) FillArea(margin+inset,y+bar+inset,filled,h-2*inset,BLACK);
    } else {
        int left=std::abs((seconds%12)-6)*(inner-inner/4)/6;
        FillArea(margin+inset+left,y+bar+inset,inner/4,h-2*inset,BLACK);
    }
    string elapsed=std::to_string(seconds)+" с";
    center(y+bar+h,bar,total?sizeText(bytes)+" из "+sizeText(total)+"   ·   "+elapsed:elapsed,29);
    if(!full) PartialUpdateBW(margin,y,w,bar*2+h);
}
void button(int x,int y,int w,int h,const string& s,Action action,bool primary=false,int px=32) {
    if(primary) FillArea(x,y,w,h,BLACK);
    else for(int i=0;i<unit(3);i++) DrawRect(x+i,y+i,w-2*i,h-2*i,BLACK);
    text(x+6,y,w-12,h,s,px,true,ALIGN_CENTER|VALIGN_MIDDLE|DOTS,primary);
    targets.push_back({x,y,w,h,action});
}
void wide(int y,const string& label,Action cb,bool primary=false) {
    button(margin,y,width-2*margin,bar,label,cb,primary,36);
}
void footer(const string& label,Action action,bool primary=true) {
    int y=height-margin-bar, left=unit(202);
    button(margin,y,left,bar,"Назад",back);
    if(action) button(2*margin+left,y,width-3*margin-left,bar,label,action,primary);
}
void drawField(bool partial) {
    int y=margin+bar+unit(12), w=width-2*margin;
    FillArea(margin,y,w,bar,WHITE);
    for(int i=0;i<unit(3);i++) DrawRect(margin+i,y+i,w-2*i,bar-2*i,BLACK);
    setFont(35);
    string tail=input+"|";
    while(tail.size()>1 && StringWidth(tail.c_str())>w-unit(40)) {
        size_t next=1;
        while(next<tail.size() && (tail[next]&0xc0)==0x80) ++next;
        tail.erase(0,next);
    }
    text(margin+unit(18),y,w-unit(36),bar,tail,35);
    if(partial) PartialUpdateBW(margin,y,w,bar);
}
void typeKey(string key) {
    if(key=="Стереть") {
        if(input.empty()) return;
        size_t last=input.size()-1;
        while(last && (input[last]&0xc0)==0x80) --last;
        input.resize(last);
    } else if(key=="Очистить") input.clear();
    else if(input.size()+key.size()<=240) input+=key;
    drawField(true);
}
void submit() {
    try {start(Task::Search,Search::start(input,byAuthor));}
    catch(const Failure& e) {errorText=e.what();retry={};draw();}
}
void drawInput() {
    int w=width-2*margin;
    text(margin,margin,w-unit(192),bar,byAuthor?"Имя или фамилия":"Название книги",35,true);
    button(width-margin-unit(185),margin,unit(185),bar,"Очистить",[](){typeKey("Очистить");},false,27);
    drawField(false);
    // Reserve fixed, disjoint rows for the query, keys and actions on E Ink.
    const vector<vector<string>> letters={
        {"йцукенгшщзх","фывапролджэ","ячсмитьбюъё"},
        {"qwertyuiop","asdfghjkl","zxcvbnm"},
        {"1234567890","-.,:;!?()","'\"/+=&№"}
    };
    const auto& lines=letters[static_cast<int>(layout)];
    int y=margin+2*bar+unit(42);
    int pitch=(height-margin-bar-unit(24)-y)/4;
    int gap=unit(6);
    for(const string& line:lines) {
        vector<string> keys;
        for(size_t i=0;i<line.size();) {
            size_t end=i+1;
            while(end<line.size() && (line[end]&0xc0)==0x80) ++end;
            keys.push_back(line.substr(i,end-i));
            i=end;
        }
        int keyW=std::min(unit(85),(width-unit(16))/int(keys.size()));
        int x=(width-int(keys.size())*keyW+gap)/2;
        for(auto key:keys) {
            button(x,y,keyW-gap,pitch-gap,key,[key](){typeKey(key);},false,37);
            x+=keyW;
        }
        y+=pitch;
    }
    int small=unit(119),del=unit(168);
    auto switchTo=[](Layout next){return [next](){layout=next;draw();};};
    bool ru=layout==Layout::Russian;
    button(margin,y,small,pitch-gap,ru?"ABC":"АБВ",switchTo(ru?Layout::Latin:Layout::Russian),false,28);
    button(margin+small+gap,y,small,pitch-gap,layout==Layout::Symbols?"ABC":"123",
           switchTo(layout==Layout::Symbols?Layout::Latin:Layout::Symbols),false,28);
    button(margin+2*(small+gap),y,w-2*small-3*gap-del,pitch-gap,"Пробел",[](){typeKey(" ");},false,29);
    button(width-margin-del,y,del,pitch-gap,"Стереть",[](){typeKey("Стереть");},false,28);
    footer("Найти",submit);
}
void openRow(size_t i) {
    const auto& q=history.back().query;
    if(q.authors) {start(Task::Search,Search::by(q.rows[i]));return;}
    book=q.rows[i];
    offsets.clear();
    offset=0;
    saved.clear();
    if(!book.fb2.empty() || !book.epub.empty()) {
        try {saved=existing(book,library);} catch(const Failure&) {}
    }
    view=View::Details;
    draw();
}
void drawList() {
    auto& list=history.back();
    auto& q=list.query;
    center(margin,bar,q.authors?"Авторы":"Книги",37,true);
    int y=margin+bar+unit(12);
    int bodyEnd=height-margin-2*bar-unit(28);
    text(margin,y,width-2*margin,unit(68),q.label,34,true);
    y+=unit(72);
    if(!q.warning.empty()) {
        center(y,unit(58),q.warning.size()>90?"Получены не все ответы":q.warning,25);
        y+=unit(58);
    }
    rows=std::max(1,(bodyEnd-y)/unit(112));
    int rowH=(bodyEnd-y)/rows;
    if(q.rows.empty()) {
        center(y,bodyEnd-y,q.links.empty()?"Ничего не найдено.\nПопробуйте другой запрос.":
               "На этой странице совпадений нет.\nПродолжите поиск.",32);
    }
    for(int r=0;r<rows && list.top+r<q.rows.size();++r) {
        const size_t idx=list.top+r;
        const auto& entry=q.rows[idx];
        FillArea(margin,y,width-2*margin,unit(2),BLACK);
        int wh=width-2*margin-unit(46);
        int topH=entry.subtitle.empty()?rowH:rowH-unit(41);
        text(margin,y+2,wh,topH,entry.title,30,true);
        if(!entry.subtitle.empty()) text(margin,y+topH,wh,rowH-topH,entry.subtitle,25);
        text(width-margin-unit(34),y,unit(34),rowH,">",33,true);
        targets.push_back({margin,y,width-2*margin,rowH,[idx](){openRow(idx);}});
        y+=rowH;
    }
    int w=(width-3*margin)/2;
    if(!list.previous.empty()) prevPage=[](){
        auto& current=history.back();
        current.top=current.previous.back();
        current.previous.pop_back();
        draw();
    };
    if(list.top+rows<q.rows.size()) nextPage=[](){
        auto& current=history.back();
        current.previous.push_back(current.top);
        current.top+=rows;
        draw();
    };
    else if(!q.links.empty()) nextPage=[](){start(Task::More,history.back().query);};
    y=height-margin-2*bar-unit(14);
    if(prevPage) button(margin,y,w,bar,"Предыдущие",prevPage,false,28);
    if(nextPage) button(2*margin+w,y,w,bar,"Ещё",nextPage);
    footer("Новый поиск",home,false);
}
void drawDetails() {
    int y=margin;
    const int w=width-2*margin;
    text(margin,y,w,unit(145),book.title,38,true);
    y+=unit(148);
    text(margin,y,w,unit(86),book.subtitle,29);
    y+=unit(98);
    FillArea(margin,y,w,unit(2),BLACK);
    y+=unit(20);
    int bottom=height-margin-2*bar-unit(24);
    if(book.description.empty()) center(y,bottom-y,"Описание отсутствует",30);
    else {
        const char* base=book.description.c_str();
        setFont(31);
        auto rest=DrawTextRect(margin,y,w,bottom-y,base+offset,ALIGN_LEFT|VALIGN_TOP);
        if(rest && *rest && rest>base+offset && rest<base+book.description.size()) {
            size_t pos=rest-base;
            nextPage=[pos](){offsets.push_back(offset);offset=pos;draw();};
        }
        if(!offsets.empty()) prevPage=[](){offset=offsets.back();offsets.pop_back();draw();};
    }
    if(prevPage) button(margin,bottom+6,(w-margin)/2,bar,"Ранее",prevPage);
    if(nextPage) button(margin+(w+margin)/2,bottom+6,(w-margin)/2,bar,"Читать ещё",nextPage);
    if(!saved.empty()) {
        footer("",{});
        text(margin+unit(230),height-margin-bar,w-unit(230),bar,"Уже скачана",31,true);
    }
    else if(book.fb2.empty() && book.epub.empty()) {
        footer("",{});
        text(margin+unit(230),height-margin-bar,w-unit(230),bar,"Нет версии FB2 или EPUB",26);
    } else footer("Скачать книгу",[](){start(Task::Download);});
}
void draw() {
    if(!visible) return;
    targets.clear();
    prevPage={};nextPage={};
    ClearScreen();
    if(job.active) {
        bool loading=job.task==Task::Download;
        center(height*(loading?10:32)/100,bar,loading?"Скачиваем книгу":"Идёт поиск…",39,true);
        if(loading) {
            center(height/5,height/7,book.title,32);
            showProgress(true);
        }
        wide(height-margin-bar,"Отмена",back);
    } else if(!errorText.empty()) {
        center(height/5,height/3,errorText,33);
        footer("Повторить",retry);
    } else if(view==View::Home) {
        center(height/9,unit(105),"Флибуста",64,true);
        center(height/9+unit(107),unit(66),"Поиск книг",34);
        int h=unit(145);
        button(margin,height*36/100,width-2*margin,h,"Найти по автору",[](){keyboard(true);},true,40);
        button(margin,height*36/100+h+margin,width-2*margin,h,"Найти по названию",[](){keyboard(false);},false,40);
        wide(height-margin-bar,"Выйти",back);
    } else if(view==View::Input) drawInput();
    else if(view==View::List) drawList();
    else if(view==View::Details) drawDetails();
    else {
        center(height/10,bar,"Книга скачана",46,true);
        center(height/4,height/6,book.title,36,true);
        center(height*42/100,bar,book.subtitle,29);
        center(height*53/100,height/9,"Откройте книгу в библиотеке PocketBook",27);
        const bool fromAuthor=history.size()>1 && history[history.size()-2].query.authors;
        wide(height*67/100,fromAuthor?"Назад к книгам автора":"Назад к результатам",back,true);
        wide(height*67/100+bar+unit(20),"На главный экран",home);
    }
    FullUpdate();
}
void measure() {
    width=ScreenWidth();
    height=ScreenHeight();
    int panel=PanelHeight();
    if(PanelHeightFBOffset) panel=std::max(panel,PanelHeightFBOffset());
    if(panel>0 && panel<=height/4) height-=panel;
    margin=unit(32);
    bar=unit(90);
}
void restoreScreen() {
    if(!visible) return;
    SetPanelType(PANEL_DISABLED);
    if(GetOrientation()!=0) SetOrientation(0);
    measure();
    draw();
}
int event(int type,int a,int b) {
    if(type==EVT_INIT) {
        SetPanelType(PANEL_DISABLED);
        SetOrientation(0);
        measure();
    } else if(type==EVT_SHOW || type==EVT_FOREGROUND || type==EVT_ACTIVATE) {
        const bool resumed=!visible || type==EVT_FOREGROUND;
        visible=true;
        restoreScreen();
        if(resumed) {
            // Some 6.11 builds restore the previous task's panel after SHOW.
            ClearTimer(restoreScreen);
            SetHardTimer("bookfinder-resume",restoreScreen,350);
        }
    } else if(type==EVT_ORIENTATION) {
        restoreScreen();
    } else if(type==EVT_REPAINT) {
        draw();
    } else if(type==EVT_HIDE || type==EVT_BACKGROUND) {
        visible=false;
        ClearTimer(restoreScreen);
        if(type==EVT_BACKGROUND) flushDownloads();
    } else if(type==EVT_POINTERUP) {
        if(!visible) return 0;
        for(auto& t:targets) {
            if(a>=t.x && b>=t.y && a<t.x+t.w && b<t.y+t.h) {
                Action action=t.action;
                action();
                return 1;
            }
        }
    } else if(type==EVT_KEYPRESS) {
        Action doKey;
        if(a==IV_KEY_BACK) doKey=back;
        else if(a==IV_KEY_PREV || a==IV_KEY_LEFT || a==IV_KEY_PREV2) doKey=prevPage;
        else if(a==IV_KEY_NEXT || a==IV_KEY_RIGHT || a==IV_KEY_NEXT2) doKey=nextPage;
        if(doKey) {doKey();return 1;}
    } else if(type==EVT_EXIT) {
        visible=false;
        ClearTimer(restoreScreen);
        ClearTimer(poll);
        job.progress.cancel=true;
        if(job.worker.joinable()) job.worker.join();
        if(job.active && job.task==Task::Download && job.done && job.problem.empty())
            pendingScan=true;
        flushDownloads();
        for(auto& f:fonts) if(f.second) CloseFont(f.second);
    } else return 0;
    return 1;
}
}
int main(int argc,char** argv) {
    if(argc==2 && opds::string(argv[1])=="--index-books") return indexer::run();
    opds::initNetwork();
    InkViewMain(event);
    return 0;
}
