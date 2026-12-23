#pragma once

#include "interface.hpp"
#include "jvm.hpp"

#include <android/bitmap.h>
#include <cmath>

namespace worlds::android {
// Android's system fonts and software Canvas replace Cairo for the headset
// guide. This runs only when a label changes, outside the per-eye draw loop.
class Painter {
    LocalFrame refs;
    Overlay& overlay;
    jobject bitmap,canvas,paint;
    jclass typeface;
    jmethodID setColor,setSize,setTypeface,createFace,measure,drawRect,drawText;

    void color(vec3 c,float alpha) {
        auto byte=[](float v){return jint(std::lround(255*v));};
        env->CallVoidMethod(paint,setColor,byte(alpha),byte(c.x),byte(c.y),byte(c.z));
    }
public:
    Painter(Overlay& o,int w,int h,float factor):overlay(o) {
        o.width=int(std::ceil(w*factor));
        o.height=int(std::ceil(h*factor));
        o.pixels.resize(size_t(o.width)*o.height);
        auto bmp=env->FindClass("android/graphics/Bitmap");
        auto config=env->FindClass("android/graphics/Bitmap$Config");
        auto cv=env->FindClass("android/graphics/Canvas");
        auto brush=env->FindClass("android/graphics/Paint");
        typeface=env->FindClass("android/graphics/Typeface");
        checkJava();
        auto argb=env->GetStaticFieldID(config,"ARGB_8888","Landroid/graphics/Bitmap$Config;");
        auto create=env->GetStaticMethodID(bmp,"createBitmap","(IILandroid/graphics/Bitmap$Config;)Landroid/graphics/Bitmap;");
        auto makeCanvas=env->GetMethodID(cv,"<init>","(Landroid/graphics/Bitmap;)V");
        auto makePaint=env->GetMethodID(brush,"<init>","(I)V");
        auto scale=env->GetMethodID(cv,"scale","(FF)V");
        setColor=env->GetMethodID(brush,"setARGB","(IIII)V");
        setSize=env->GetMethodID(brush,"setTextSize","(F)V");
        setTypeface=env->GetMethodID(brush,"setTypeface","(Landroid/graphics/Typeface;)Landroid/graphics/Typeface;");
        createFace=env->GetStaticMethodID(typeface,"create","(Ljava/lang/String;I)Landroid/graphics/Typeface;");
        measure=env->GetMethodID(brush,"measureText","(Ljava/lang/String;)F");
        drawRect=env->GetMethodID(cv,"drawRect","(FFFFLandroid/graphics/Paint;)V");
        drawText=env->GetMethodID(cv,"drawText","(Ljava/lang/String;FFLandroid/graphics/Paint;)V");
        checkJava();
        bitmap=env->CallStaticObjectMethod(bmp,create,o.width,o.height,env->GetStaticObjectField(config,argb));
        checkJava();
        canvas=env->NewObject(cv,makeCanvas,bitmap);
        paint=env->NewObject(brush,makePaint,1); // Paint.ANTI_ALIAS_FLAG
        checkJava();
        env->CallVoidMethod(canvas,scale,factor,factor);
        checkJava();
    }
    ~Painter() {
        AndroidBitmapInfo info{};
        void* data{};
        if(AndroidBitmap_getInfo(env,bitmap,&info)!=ANDROID_BITMAP_RESULT_SUCCESS ||
           info.format!=ANDROID_BITMAP_FORMAT_RGBA_8888 ||
           AndroidBitmap_lockPixels(env,bitmap,&data)!=ANDROID_BITMAP_RESULT_SUCCESS) {
            env->ExceptionClear();
            return;
        }
        // The shared finish shader consumes premultiplied BGRA, like Cairo.
        for(int y=0;y<overlay.height;++y) {
            auto* in=reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(data)+y*info.stride);
            auto* out=overlay.pixels.data()+y*overlay.width;
            for(int x=0;x<overlay.width;++x) {
                uint32_t c=in[x];
                out[x]=(c&0xff00ff00u)|((c&255u)<<16)|((c>>16)&255u);
            }
        }
        AndroidBitmap_unlockPixels(env,bitmap);
        ++overlay.revision;
    }
    void rect(float x,float y,float w,float h,vec3 c,float alpha=1) {
        color(c,alpha);
        env->CallVoidMethod(canvas,drawRect,x,y,x+w,y+h,paint);
        checkJava();
    }
    void text(std::string_view s,float x,float y,float size,vec3 c,
              float align=0,const char* font="sans-serif",bool bold=false,float maxWidth=0) {
        LocalFrame frame;
        auto str=env->NewStringUTF(std::string(s).c_str());
        auto face=env->CallStaticObjectMethod(typeface,createFace,env->NewStringUTF(font),int(bold));
        checkJava();
        env->CallObjectMethod(paint,setTypeface,face);
        env->CallVoidMethod(paint,setSize,size);
        color(c,1);
        auto width=env->CallFloatMethod(paint,measure,str);
        checkJava();
        if(maxWidth>0 && width>maxWidth) {
            env->CallVoidMethod(paint,setSize,size*maxWidth/width);
            width=maxWidth;
        }
        env->CallVoidMethod(canvas,drawText,str,x-width*align,y,paint);
        checkJava();
    }
    void label(std::string_view s,float x,float y,vec3 c,float size=11.f) {
        text(s,x,y,size,c,0.f,"monospace",true);
    }
};
} // namespace worlds::android
