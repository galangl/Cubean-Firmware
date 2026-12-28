#include "orientation.hpp"
#include <cassert>
#include <vector>
int main(){
 using Panel=cubean::PanelOrientation;
 Panel panel;
 lv_display_t display; lv_indev_t touch;
 lv_area_t full{0,0,799,479};
 std::vector<uint8_t> a(Panel::bytes),b(a),canvas(a),out(400*240*3);
 panel.attach(&display,&touch,a.data(),b.data(),[](auto*,auto*,auto*){});
 assert(!panel.castCopy(out.data()));
 for(int i=0;i<Panel::bytes;i++) b[i]=canvas[i]=(i*37+i/319)%251;
 for(bool flip:{false,true}){
  panel.set(flip,canvas.data());
  assert(!panel.castCopy(out.data()));
  callback(&display,&full,flip?canvas.data():b.data());
  assert(panel.castCopy(out.data()));
  std::vector<uint8_t> raw(Panel::bytes);
  bool inverted=false;
  assert(panel.nativeCopy(raw.data(),inverted) && inverted==flip);
  for(int i=0;i<Panel::bytes;i+=3)
   assert(!memcmp(raw.data()+(flip?Panel::bytes-i-3:i),canvas.data()+i,3));
  for(int y=0;y<240;++y) for(int x=0;x<400;++x)
   assert(!memcmp(&out[(y*400+x)*3], &canvas[(2*y*800+2*x)*3],3));
 }
}
