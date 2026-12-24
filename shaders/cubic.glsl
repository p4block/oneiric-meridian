// Five bilinear samples approximate a Catmull-Rom reconstruction. Combine
// the central taps, drop the four low-weight corners and renormalise.
struct Cubic {
    vec2 base,center,low,mid,high;
};
Cubic cubicKernel(vec2 pixel) {
    vec2 base=floor(pixel-.5)+.5;
    vec2 f=pixel-base;
    vec2 w0=f*(-.5+f*(1.-.5*f));
    vec2 w1=1.+f*f*(-2.5+1.5*f);
    vec2 w2=f*(.5+f*(2.-1.5*f));
    vec2 w3=.5*f*f*(f-1.);
    vec2 w=w1+w2;
    return Cubic(base,base+w2/w,w0,w,w3);
}
