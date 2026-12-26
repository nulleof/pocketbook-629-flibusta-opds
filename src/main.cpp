#include "catalog.hpp"
#include <algorithm>
#include <functional>
#include <map>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <inkview.h>

namespace {
using namespace opds;
using std::vector;
using Action=std::function<void()>;
#ifdef UI_TEST
const string library="build/ui-books";
#else
const string library="/mnt/ext1/Books";
#endif
enum class View { Home, List, Details, Saved };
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
char input[512]{};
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
int shown=-1;

void draw();
void showProgress(int pct);
void back();
void poll();
void start(Task task,Search query={});
void home() {
    history.clear();
    errorText.clear();
    retry={};
    view=View::Home;
    draw();
}
void keyboard(bool author,bool reset) {
    byAuthor=author;
    if(reset) input[0]=0;
    OpenKeyboard(author?"Имя или фамилия":"Название книги",input,120,KBD_NORMAL,[](char* text) {
        if(!text || !*text) {draw();return;}
        try {start(Task::Search,Search::start(text,byAuthor));}
        catch(const Failure& e) {errorText=e.what();retry=[](){keyboard(byAuthor,false);};draw();}
    });
}
void refreshLibrary(const string& path) {
    BookReady(path.c_str());
    // On some firmwares BookReady alone does not refresh the bookshelf.
    static pid_t scanner=0;
    if(scanner>0 && waitpid(scanner,nullptr,WNOHANG)==0) return;
    for(const char* app:{"/ebrmain/bin/scanner.app","/ebrmain/cramfs/bin/scanner.app"}) {
        if(access(app,X_OK)) continue;
        char* argv[]={const_cast<char*>(app),nullptr};
        if(!posix_spawn(&scanner,app,nullptr,nullptr,argv,environ)) break;
    }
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
    job.progress.percent=-1;
    job.waits=0;
    shown=-1;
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
        int pct=job.progress.percent;
        if(job.task==Task::Download && pct>=0 && pct/10!=shown) {
            shown=pct/10;
            showProgress(std::min(shown*10,100));
        }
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
        refreshLibrary(saved);
        view=View::Saved;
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
    if(job.active) {job.progress.cancel=true;return;}
    if(!errorText.empty()) {errorText.clear();retry={};}
    else if(view==View::Home) {CloseApp();return;}
    else if(view==View::List) {
        history.pop_back();
        if(history.empty()) view=View::Home;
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
void showProgress(int pct) {
    FillArea(margin,height/2,width-2*margin,bar,WHITE);
    center(height/2,bar,std::to_string(pct)+" %",34);
    PartialUpdateBW(margin,height/2,width-2*margin,bar);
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
void header(const string& title) {
    button(margin,margin,unit(168),bar,"Назад",back);
    text(margin+unit(195),margin,width-2*margin-unit(195),bar,title,36,true,ALIGN_RIGHT|VALIGN_MIDDLE|DOTS);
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
    header(q.authors?"Авторы":"Книги");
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
    wide(height-margin-bar,"Новый поиск",home);
}
void readBook() {
    if(!saved.empty()) OpenBook(saved.c_str(),nullptr,0);
}
void drawDetails() {
    header("О книге");
    int y=margin+bar+unit(20);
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
    if(!saved.empty()) wide(height-margin-bar,"Читать сейчас",readBook,true);
    else if(book.fb2.empty() && book.epub.empty()) center(height-margin-bar,bar,"Нет версии FB2 или EPUB",30);
    else wide(height-margin-bar,"Скачать книгу",[](){start(Task::Download);},true);
}
void draw() {
    targets.clear();
    prevPage={};nextPage={};
    ClearScreen();
    if(job.active) {
        bool loading=job.task==Task::Download;
        center(height*32/100,bar,loading?"Скачиваем книгу…":"Идёт поиск…",39,true);
        if(loading && shown>=0) center(height/2,bar,std::to_string(shown*10)+" %",34);
        wide(height-margin-bar,"Отмена",back);
    } else if(!errorText.empty()) {
        center(height/5,height/3,errorText,33);
        wide(height-2*bar-2*margin,"Повторить",retry,true);
        wide(height-bar-margin,"Назад",back);
    } else if(view==View::Home) {
        center(height/9,unit(105),"Флибуста",64,true);
        center(height/9+unit(107),unit(66),"Поиск книг",34);
        int h=unit(145);
        button(margin,height*38/100,width-2*margin,h,"Найти по автору",[](){keyboard(true,true);},true,40);
        button(margin,height*38/100+h+margin,width-2*margin,h,"Найти по названию",[](){keyboard(false,true);},false,40);
        wide(height-margin-bar,"Выйти",back);
    } else if(view==View::List) drawList();
    else if(view==View::Details) drawDetails();
    else {
        center(height/7,bar,"Книга скачана",46,true);
        center(height/4,height/5,book.title,36,true);
        center(height*45/100,bar,book.subtitle,29);
        wide(height-3*bar-2*margin,"Читать сейчас",readBook,true);
        wide(height-2*bar-margin,"Найти ещё книги",back);
    }
    FullUpdate();
}
int event(int type,int a,int b) {
    if(type==EVT_INIT) {
        SetOrientation(0);
        width=ScreenWidth();height=ScreenHeight();
        margin=unit(32);bar=unit(90);
    } else if(type==EVT_SHOW) draw();
    else if(type==EVT_POINTERUP) {
        for(auto& t:targets) {
            if(a>=t.x && b>=t.y && a<t.x+t.w && b<t.y+t.h) {
                Action action=t.action;
                action();
                break;
            }
        }
    } else if(type==EVT_KEYPRESS) {
        Action doKey;
        if(a==IV_KEY_BACK) doKey=back;
        else if(a==IV_KEY_PREV || a==IV_KEY_LEFT || a==IV_KEY_PREV2) doKey=prevPage;
        else if(a==IV_KEY_NEXT || a==IV_KEY_RIGHT || a==IV_KEY_NEXT2) doKey=nextPage;
        if(doKey) doKey();
    } else if(type==EVT_EXIT) {
        ClearTimer(poll);
        job.progress.cancel=true;
        if(job.worker.joinable()) job.worker.join();
        for(auto& f:fonts) if(f.second) CloseFont(f.second);
    }
    return 0;
}
}
int main() {
    opds::initNetwork();
    InkViewMain(event);
    return 0;
}
