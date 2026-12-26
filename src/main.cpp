#include "http.hpp"
#include <inkview.h>

static int event(int type,int,int) {
    if(type==EVT_SHOW) {
        ClearScreen();
        auto font=OpenFont(DEFAULTFONTB,38,1);
        SetFont(font,BLACK);
        DrawTextRect(0,0,ScreenWidth(),ScreenHeight(),"Поиск книг",ALIGN_CENTER|VALIGN_MIDDLE);
        FullUpdate();
        CloseFont(font);
    }
    if(type==EVT_POINTERUP || type==EVT_KEYPRESS) CloseApp();
    return 0;
}
int main() {
    opds::initNetwork();
    InkViewMain(event);
    return 0;
}
