#pragma once

// GDI ignores alpha when drawing text and controls. Copy only changed pixels
// into a separate premultiplied BGRA surface, leaving the paint buffer intact.
struct RoundedWindow {
    HDC dc=nullptr;
    HBITMAP bitmap=nullptr;
    HGDIOBJ previous=nullptr;
    DWORD* pixels=nullptr;
    int w=0,h=0,radius=0;
    vector<BYTE> corner;
    int lastAlpha=-1;

    void reset() {
        if(dc && previous) SelectObject(dc,previous);
        if(bitmap) DeleteObject(bitmap);
        if(dc) DeleteDC(dc);
        dc=nullptr;bitmap=nullptr;previous=nullptr;pixels=nullptr;
        lastAlpha=-1;
    }
    void makeCorner(int r) {
        radius=r;
        corner.resize(r*r);
        // Cache the fraction covered by the quarter circle. Only boundary
        // pixels need supersampling. The other corners mirror this one.
        for(int y=0;y<r;++y) for(int x=0;x<r;++x) {
            int dx=r-x,dy=r-y;
            auto& alpha=corner[y*r+x];
            if(dx*dx+dy*dy<=r*r) alpha=255;
            else if((dx-1)*(dx-1)+(dy-1)*(dy-1)>=r*r) alpha=0;
            else {
                int covered=0;
                for(int j=0;j<8;++j) for(int i=0;i<8;++i) {
                    int a=16*dx-2*i-1,b=16*dy-2*j-1;
                    covered+=a*a+b*b<=256*r*r;
                }
                alpha=BYTE((covered*255+32)/64);
            }
        }
    }
    bool prepare(HDC source,int width,int height,int r) {
        reset();
        w=width;h=height;
        r=min(r,min(w,h)/2);
        if(radius!=r) makeCorner(r);
        BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=w;info.bmiHeader.biHeight=-h;
        info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
        info.bmiHeader.biCompression=BI_RGB;
        dc=CreateCompatibleDC(source);
        void* bits=nullptr;
        bitmap=CreateDIBSection(source,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if(dc && bitmap) previous=SelectObject(dc,bitmap);
        if(!previous || !bits) {reset();return false;}
        pixels=static_cast<DWORD*>(bits);
        return true;
    }
    static DWORD premultiply(DWORD rgb,DWORD alpha) {
        if(!alpha) return 0;
        if(alpha==255) return rgb|0xff000000u;
        auto channel=[&](int shift){return ((((rgb>>shift)&255)*alpha+127)/255)<<shift;};
        return (alpha<<24)|channel(16)|channel(8)|channel(0);
    }
    bool copy(HDC source,const RECT& rect) {
        if(!BitBlt(dc,rect.left,rect.top,rect.right-rect.left,rect.bottom-rect.top,
                   source,rect.left,rect.top,SRCCOPY)) return false;
        GdiFlush();
        for(int y=rect.top;y<rect.bottom;++y) {
            DWORD* row=pixels+y*w;
            int v=min(y,h-1-y);
            if(v>=radius) {
                for(int x=rect.left;x<rect.right;++x) row[x]|=0xff000000u;
                continue;
            }
            for(int x=rect.left;x<rect.right;++x) {
                int u=min(x,w-1-x);
                row[x]=premultiply(row[x],u<radius?corner[v*radius+u]:255);
            }
        }
        return true;
    }
    bool show(HWND hwnd,HDC source,int width,int height,int r,BYTE opacity,RECT dirty) {
        RECT full{0,0,width,height};
        if(!dc || w!=width || h!=height || radius!=min(r,min(width,height)/2)) {
            if(!prepare(source,width,height,r)) return false;
        }
        if(opacity!=lastAlpha) dirty=full;
        if(!IntersectRect(&dirty,&full,&dirty)) return true;
        if(!copy(source,dirty)) return false;
        return composite(hwnd,opacity,dirty);
    }
    // Opacity-only changes can reuse the premultiplied surface.
    bool composite(HWND hwnd,BYTE opacity,RECT dirty) {
        POINT origin{};
        SIZE size{w,h};
        BLENDFUNCTION blend{AC_SRC_OVER,0,opacity,AC_SRC_ALPHA};
        UPDATELAYEREDWINDOWINFO info{};
        info.cbSize=sizeof(info);info.psize=&size;info.hdcSrc=dc;info.pptSrc=&origin;
        info.pblend=&blend;info.dwFlags=ULW_ALPHA;info.prcDirty=&dirty;
        if(!UpdateLayeredWindowIndirect(hwnd,&info)) return false;
        lastAlpha=opacity;
        return true;
    }
};
