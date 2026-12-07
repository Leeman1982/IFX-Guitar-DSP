#include "Controller.hpp"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>

namespace zombi {
namespace {
constexpr int width=690,height=484;
constexpr COLORREF back=RGB(26,30,29), panel=RGB(37,43,40), accent=RGB(158,230,152), ink=RGB(227,231,224);
const char* names[]={"TS Boost","Noise Gate","Overdrive","10-Band EQ","Chorus","Delay"};
class Editor final : public IPlugView {
    Controller* controller;
    HWND window=nullptr, pages[6]{},toggles[6]{}, rowLabel[10]{},sliders[10]{},readouts[10]{};
    HWND masterSlider=nullptr,masterText=nullptr,bypassButton=nullptr,stageName=nullptr;
    HFONT normal=nullptr,large=nullptr;
    HBRUSH background=CreateSolidBrush(back),section=CreateSolidBrush(panel);
    int selected=FX_OVERDRIVE,gesture=-1;
    Settings last{};
    HWND child(const char* cls,const char* text,DWORD style,int x,int y,int w,int h,int id,bool heading=false) {
        HWND item=CreateWindowExA(0,cls,text,WS_CHILD|WS_VISIBLE|style,x,y,w,h,window,
                           reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleA(nullptr),nullptr);
        SendMessage(item,WM_SETFONT,reinterpret_cast<WPARAM>(heading?large:normal),TRUE);
        return item;
    }
    HWND slider(int x,int y,int w,int id) {
        return child(TRACKBAR_CLASSA,"",WS_TABSTOP|TBS_HORZ|TBS_NOTICKS,x,y,w,24,id);
    }
    void endGesture(){
        if(gesture>=0 && controller->handler) controller->handler->endEdit(gesture);
        gesture=-1;
    }
    void change(int id,int pos,bool discrete) {
        if(gesture!=id) {
            endGesture(); gesture=id;
            if(controller->handler) controller->handler->beginEdit(id);
        }
        controller->values[id]=pos;
        if(controller->handler) controller->handler->performEdit(id,controller->getParamNormalized(id));
        if(discrete) endGesture();
        refresh();
    }
    void refresh(bool force=false) {
        auto& v=controller->values; const auto& m=layout();
        for(int fx=0;fx<6;++fx) {
            int id=m.enable[fx];
            if(force||last[id]!=v[id]) SendMessage(toggles[fx],BM_SETCHECK,v[id]?BST_CHECKED:BST_UNCHECKED,0);
        }
        if(force) {
            SetWindowTextA(stageName,names[selected]);
            for(int fx=0;fx<6;++fx) SendMessage(pages[fx],BM_SETCHECK,fx==selected?BST_CHECKED:BST_UNCHECKED,0);
        }
        int first=m.enable[selected]+1, limit=selected==FX_DELAY?master:m.enable[selected+1];
        for(int j=0;j<10;++j) {
            int id=first+j;
            if(force) {
                for(HWND ctrl:{rowLabel[j],sliders[j],readouts[j]}) ShowWindow(ctrl,id<limit?SW_SHOW:SW_HIDE);
                if(id<limit) {
                    SetWindowTextA(rowLabel[j],m.controls[id].label);
                    SendMessage(sliders[j],TBM_SETRANGE,TRUE,MAKELONG(0,m.controls[id].steps));
                    SendMessage(sliders[j],TBM_SETPAGESIZE,0,std::max(1,m.controls[id].steps/10));
                }
            }
            if(id<limit && (force||last[id]!=v[id])) {
                char value[64]; displayValue(id,v[id],value,sizeof value,true);
                SetWindowTextA(readouts[j],value); SendMessage(sliders[j],TBM_SETPOS,TRUE,v[id]);
            }
        }
        if(force||last[master]!=v[master]) {
            char value[64]; displayValue(master,v[master],value,sizeof value,true);
            SetWindowTextA(masterText,value); SendMessage(masterSlider,TBM_SETPOS,TRUE,v[master]);
        }
        if(force||last[bypass]!=v[bypass]) SendMessage(bypassButton,BM_SETCHECK,v[bypass]?BST_CHECKED:BST_UNCHECKED,0);
        last=v;
    }
    void build() {
        normal=CreateFontA(-16,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,"Segoe UI");
        large=CreateFontA(-25,0,0,0,FW_BOLD,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,"Segoe UI");
        child("STATIC","ZOMBI SS",SS_LEFT,18,10,145,34,0,true);
        child("STATIC","MULTI-EFFECT",SS_LEFT,169,20,150,25,0);
        bypassButton=child("BUTTON","Bypass",BS_AUTOCHECKBOX|BS_PUSHLIKE|WS_TABSTOP,568,12,100,30,301);
        child("STATIC","SIGNAL CHAIN",SS_LEFT,18,69,150,25,0);
        for(int i=0;i<6;++i) {
            int y=104+i*46;
            toggles[i]=child("BUTTON","",BS_AUTOCHECKBOX|WS_TABSTOP,20,y+7,18,22,110+i);
            pages[i]=child("BUTTON",names[i],BS_CHECKBOX|BS_PUSHLIKE|WS_TABSTOP,46,y,132,34,100+i);
        }
        stageName=child("STATIC","",SS_LEFT,203,65,450,34,0,true);
        for(int j=0;j<10;++j) {
            int y=108+29*j;
            rowLabel[j]=child("STATIC","",SS_LEFT,204,y+2,92,23,0);
            sliders[j]=slider(301,y,257,200+j);
            readouts[j]=child("STATIC","",SS_RIGHT,563,y+2,103,23,0);
        }
        child("STATIC","MASTER",SS_LEFT,20,432,100,25,0);
        masterSlider=slider(161,430,399,300);
        SendMessage(masterSlider,TBM_SETRANGE,TRUE,MAKELONG(0,layout().controls[master].steps));
        masterText=child("STATIC","",SS_RIGHT,571,433,95,25,0);
        refresh(true); SetTimer(window,1,50,nullptr);
    }
    static LRESULT CALLBACK proc(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR ptr) {
        auto& e=*reinterpret_cast<Editor*>(ptr);
        switch(msg) {
        case WM_COMMAND:
            if(HIWORD(w)==BN_CLICKED) {
                int id=LOWORD(w);
                if(id>=100&&id<106) { e.endGesture(); e.selected=id-100; e.refresh(true); return 0; }
                if((id>=110&&id<116)||id==301) {
                    int param=id==301?bypass:layout().enable[id-110];
                    e.change(param,1-e.controller->values[param],true); return 0;
                }
            } break;
        case WM_HSCROLL: {
            HWND control=reinterpret_cast<HWND>(l); if(!control) break;
            int idx=GetDlgCtrlID(control);
            if(idx!=300 && (idx<200 || idx>=210)) break;
            int id=idx==300?master:layout().enable[e.selected]+1+idx-200;
            if(LOWORD(w)==TB_ENDTRACK) { e.endGesture(); return 0; }
            e.change(id,int(SendMessage(control,TBM_GETPOS,0,0)),LOWORD(w)!=TB_THUMBTRACK);
            return 0;
        }
        case WM_TIMER: e.refresh(); return 0;
        case WM_ERASEBKGND: {
            HDC dc=reinterpret_cast<HDC>(w); RECT r; GetClientRect(hwnd,&r); FillRect(dc,&r,e.background);
            RECT center={192,58,width-10,408}; FillRect(dc,&center,e.section); return 1;
        }
        case WM_CTLCOLORBTN:
        case WM_CTLCOLORSTATIC: {
            HWND item=reinterpret_cast<HWND>(l); RECT r; GetWindowRect(item,&r);
            POINT point={r.left,r.top}; ScreenToClient(hwnd,&point);
            bool inside=point.x>=192 && point.y>=58 && point.y<408;
            HDC dc=reinterpret_cast<HDC>(w); SetBkColor(dc,inside?panel:back);
            SetTextColor(dc,item==e.stageName||item==e.masterText?accent:ink);
            return reinterpret_cast<LRESULT>(inside?e.section:e.background);
        }
        case WM_NCDESTROY: e.endGesture(); e.window=nullptr; RemoveWindowSubclass(hwnd,proc,1); break;
        }
        return DefSubclassProc(hwnd,msg,w,l);
    }
public:
    explicit Editor(Controller* c):controller(c) { c->addRef(); }
    ~Editor(){ removed(); DeleteObject(background); DeleteObject(section); controller->release(); }
    ZOMBI_REFS
    tresult PLUGIN_API queryInterface(const TUID iid,void** obj) override { return provide(obj,same(iid,IPlugView_iid)||same(iid,FUnknown_iid)?this:nullptr); }
    tresult PLUGIN_API isPlatformTypeSupported(FIDString t) override { return t && !std::strcmp(t,kPlatformTypeHWND)?kResultOk:kResultFalse; }
    tresult PLUGIN_API attached(void* parent,FIDString t) override {
        if(!parent||window||isPlatformTypeSupported(t)!=kResultOk) return kResultFalse;
        INITCOMMONCONTROLSEX init{sizeof init,ICC_BAR_CLASSES}; InitCommonControlsEx(&init);
        window=CreateWindowExA(WS_EX_CONTROLPARENT,"STATIC","ZOMBI SS Multi-Effect",WS_CHILD|WS_VISIBLE|WS_CLIPCHILDREN,
                    0,0,width,height,static_cast<HWND>(parent),nullptr,GetModuleHandleA(nullptr),nullptr);
        if(!window || !SetWindowSubclass(window,proc,1,reinterpret_cast<DWORD_PTR>(this))) { removed(); return kResultFalse; }
        build(); return kResultOk;
    }
    tresult PLUGIN_API removed() override {
        if(window) DestroyWindow(window); window=nullptr;
        if(normal) DeleteObject(normal); normal=nullptr;
        if(large) DeleteObject(large); large=nullptr; return kResultOk;
    }
    tresult PLUGIN_API onWheel(float) override { return kResultFalse; }
    tresult PLUGIN_API onKeyDown(char16,int16,int16) override { return kResultFalse; }
    tresult PLUGIN_API onKeyUp(char16,int16,int16) override { return kResultFalse; }
    tresult PLUGIN_API getSize(ViewRect* r) override { if(!r) return kInvalidArgument; *r={0,0,width,height}; return kResultOk; }
    tresult PLUGIN_API onSize(ViewRect* r) override {
        if(!r) return kInvalidArgument;
        if(window) SetWindowPos(window,nullptr,0,0,r->getWidth(),r->getHeight(),SWP_NOMOVE|SWP_NOZORDER);
        return kResultOk;
    }
    tresult PLUGIN_API onFocus(TBool) override { return kResultOk; }
    tresult PLUGIN_API setFrame(IPlugFrame*) override { return kResultOk; }
    tresult PLUGIN_API canResize() override { return kResultFalse; }
    tresult PLUGIN_API checkSizeConstraint(ViewRect* r) override { if(!r) return kInvalidArgument; r->right=r->left+width; r->bottom=r->top+height; return kResultOk; }
};
}
IPlugView* Controller::createView(FIDString name) {
    return name && !std::strcmp(name,ViewType::kEditor) ? new Editor(this):nullptr;
}
}
#else
namespace zombi { IPlugView* Controller::createView(FIDString){ return nullptr; } }
#endif
namespace zombi { IEditController* newController() { return new Controller; } }
