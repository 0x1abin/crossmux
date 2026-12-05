"""Exercise the production Plus image-only idle methods against host seams."""
from pathlib import Path
import unittest
from test_reading_ui_regressions import method, run_cpp

ROOT = Path(__file__).resolve().parents[2]


class PlusImagePrewarmTest(unittest.TestCase):
    def test_only_cache_only_decoders_are_admitted(self):
        page_source = (ROOT / 'lib/Epub/Epub/Page.cpp').read_text()
        production = method(page_source, 'bool canWarmImagePath(') + '\n' + method(page_source, 'bool Page::canWarmImages(')
        program = r'''#include <cassert>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
constexpr int TAG_PageImage=2;
struct ImageBlock {std::string path;bool cold;bool needsDecode()const{return cold;}const std::string& getImagePath()const{return path;}};
struct Element {virtual ~Element()=default;virtual int getTag()const{return 1;}};
struct PageImage:Element {
 ImageBlock block;PageImage(std::string p,bool c):block{p,c}{}
 int getTag()const override{return TAG_PageImage;}const ImageBlock& getImageBlock()const{return block;}
};
struct Page {std::vector<std::unique_ptr<Element>> elements;bool canWarmImages()const;};
''' + production + r'''
int main(){
 for(const char* ext:{".jpg",".jpeg",".png",".JPG",".JPEG",".PnG"})assert(canWarmImagePath(std::string("/book/image")+ext));
 for(const char* ext:{".gif",".GIF",".bmp",".svg",".webp","",".png.bad"})assert(!canWarmImagePath(std::string("image")+ext));
 Page p;assert(!p.canWarmImages());p.elements.push_back(std::make_unique<Element>());assert(!p.canWarmImages());
 p.elements.push_back(std::make_unique<PageImage>("image.jpg",true));assert(p.canWarmImages());
 p.elements.push_back(std::make_unique<PageImage>("image.gif",true));assert(!p.canWarmImages());
 static_cast<PageImage&>(*p.elements.back()).block.cold=false;assert(p.canWarmImages());
 static_cast<PageImage&>(*p.elements[1]).block.cold=false;assert(!p.canWarmImages());
}
'''
        run_cpp(program)
        self.assertIn('if (!canWarmImages()) return false;', method(page_source, 'bool Page::warmImages('))

    def test_admission_restore_cancellation_identity_and_release(self):
        source = (ROOT / 'src/activities/reader/EpubReaderActivity.cpp').read_text()
        production = '\n'.join(method(source, name) for name in (
            'ReaderPageCacheKey EpubReaderActivity::pageCacheKey(',
            'void EpubReaderActivity::freeImagePrewarm(',
            'void EpubReaderActivity::renderImageIdle('))
        program = r'''
#include <array>
#include <cassert>
#include <cstring>
#include <memory>
#include "ReaderPageCache.h"
#include "CancelCheck.h"
template<class... Args> void log(Args...){}
#define LOG_DBG(...) log(__VA_ARGS__)
#define LOG_ERR(...) log(__VA_ARGS__)
unsigned millis(){return 0;}
template<class F> struct ScopedCleanup { F fn; ~ScopedCleanup(){fn();} };
struct Manager {
 bool stopped=false,switching=false;
 bool idleRenderCancelled(uint32_t generation)const{return stopped||switching||generation!=1;}
 bool isSwitchPending()const{return switching;}
} activityManager;
struct Settings {
 ReaderRenderSpec spec;
 uint8_t orientation=0,fakeBold=0,textAntiAliasing=1,readingBackgroundEnabled=0;
 uint8_t readingGuideLineEnabled=0,readingGuideLineStyle=0;int8_t readingGuideLineOffset=0;
} SETTINGS;
struct HalMemory {
 struct Heap {size_t freeBytes=128*1024,largestBlockBytes=64*1024;};
 static Heap& heap(){static Heap value;return value;}
 static Heap getInternalHeap(){return heap();}
};
namespace memory {
 int allocations=0,live=0;bool fail=false,headroom=true,starveOnAllocate=false;
 struct Free {void operator()(uint8_t* p)const{delete[] p;--live;}};
 using ByteBuffer=std::unique_ptr<uint8_t,Free>;
 bool psramHasHeadroom(size_t,size_t,size_t){return headroom;}
 ByteBuffer makePsramByteBufferUninitializedNoThrow(size_t n){
  ++allocations;if(fail)return {}; ++live;if(starveOnAllocate)HalMemory::heap().freeBytes=1;return ByteBuffer(new uint8_t[n]);
 }
}
int releases=0,warms=0;bool failWarm=false,cancelWarm=false,loaned=false;
struct ImageBlock {static void releaseRenderCache(){assert(!loaned);++releases;}};
struct GfxRenderer {
 enum RenderMode {BW,GRAY}; RenderMode mode=GRAY;
 std::array<uint8_t,16> frame;bool present=true,inverted=false;
 GfxRenderer(){frame.fill(0xa5);}
 bool hasFrameBuffer()const{return present;}
 bool isInverted()const{return inverted;}
 int getScreenWidth()const{return 16;}int getScreenHeight()const{return 8;}
 size_t getBufferSize()const{return frame.size();}
 uint8_t* getFrameBuffer(){return frame.data();}
 RenderMode getRenderMode()const{return mode;}void setRenderMode(RenderMode m){mode=m;}
 struct PixelScope {explicit PixelScope(GfxRenderer&) {}};
 struct FrameBufferLoan {explicit FrameBufferLoan(GfxRenderer&){assert(!loaned);loaned=true;}~FrameBufferLoan(){loaned=false;}};
};
struct Page {
 bool cold=true,warmable=true;
 bool canWarmImages()const{return cold&&warmable;}
 bool warmImages(GfxRenderer& r,int left,int top,CancelCheck c){
  assert(loaned && left==1 && top==1);++warms;r.frame.fill(0x11);r.mode=GfxRenderer::BW;
  if(cancelWarm)activityManager.stopped=true;
  return !failWarm&&!c.isCancelled();
 }
};
struct Section {
 int currentPage=4,pageCount=10,loads=0,last=-1;
 bool building=false,cold=true,fail=false,cancelLoad=false,unsupported=false,starveLoad=false,starvePsram=false;
 bool isBuilding()const{return building;}
 std::unique_ptr<Page> loadPage(int page){
  ++loads;last=page;if(cancelLoad)activityManager.stopped=true;if(fail)return {};
  if(starveLoad)HalMemory::heap().freeBytes=1;if(starvePsram)memory::headroom=false;
  auto p=std::make_unique<Page>();p->cold=cold;p->warmable=!unsupported;return p;
 }
};
struct EpubReaderActivity {
 GfxRenderer renderer;std::unique_ptr<Section> section=std::make_unique<Section>();
 memory::ByteBuffer imagePrewarmStash_;
 ReaderPageCacheKey renderedPageKey_;
 uint32_t sectionGeneration_=1,renderEpoch_=1;int currentSpineIndex=2;
 enum class Overlay {None,Menu};Overlay overlay=Overlay::None;
 enum class FontPromptState {Idle,Prompt};FontPromptState fontPromptState=FontPromptState::Idle;
 bool pageBufferStale=false;
 ReaderRenderSpec effectiveRenderSpec(uint16_t w,uint16_t h)const{
  auto spec=SETTINGS.spec;spec.viewportWidth=w;spec.viewportHeight=h;return spec;
 }
 ReaderPageCacheKey pageCacheKey(int,int,int,int,int)const;
 void renderImageIdle(uint32_t);void freeImagePrewarm();
 EpubReaderActivity(){renderedPageKey_=pageCacheKey(4,1,1,1,1);}
};
''' + production + r'''
void reset(){assert(memory::live==0);memory::allocations=0;memory::fail=false;memory::headroom=true;memory::starveOnAllocate=false;
 activityManager={};SETTINGS={};HalMemory::heap()={};warms=0;releases=0;failWarm=false;cancelWarm=false;}
int main(){
 for(int outcome=0;outcome<3;++outcome){
  reset();EpubReaderActivity r;const auto frame=r.renderer.frame;
  failWarm=outcome==1;cancelWarm=outcome==2;r.renderImageIdle(1);
  assert(warms==1 && releases==1 && memory::allocations==1 && memory::live==1);
  assert(r.section->last==5 && r.renderer.frame==frame && r.renderer.mode==GfxRenderer::GRAY && !loaned);
  activityManager.stopped=false;failWarm=false;cancelWarm=false;r.renderImageIdle(1);
  assert(memory::allocations==1 && warms==2);r.freeImagePrewarm();assert(memory::live==0);
 }
 for(int condition=0;condition<18;++condition){
  reset();EpubReaderActivity r;
  switch(condition){
   case 0:r.section->building=true;break;
   case 1:r.section->currentPage=9;r.renderedPageKey_=r.pageCacheKey(9,1,1,1,1);break;
   case 2:activityManager.stopped=true;break;
   case 3:activityManager.switching=true;break;
   case 4:r.overlay=EpubReaderActivity::Overlay::Menu;break;
   case 5:r.fontPromptState=EpubReaderActivity::FontPromptState::Prompt;break;
   case 6:r.pageBufferStale=true;break;
   case 7:r.renderer.present=false;break;
   case 8:++r.sectionGeneration_;break;
   case 9:++r.renderEpoch_;break;
   case 10:++r.currentSpineIndex;break;
   case 11:++SETTINGS.orientation;break;
   case 12:++SETTINGS.spec.fontId;break;
   case 13:HalMemory::heap().freeBytes=65535;break;
   case 14:HalMemory::heap().largestBlockBytes=32767;break;
   case 15:memory::headroom=false;break;
   case 16:r.section.reset();break;
   case 17:r.section->currentPage=3;break;
  }
  r.renderImageIdle(1);assert(warms==0 && memory::allocations==0);
 }
 for(int condition=0;condition<8;++condition){
  reset();EpubReaderActivity r;
  if(condition==0)r.section->cold=false;
  if(condition==1)r.section->fail=true;
  if(condition==2)r.section->cancelLoad=true;
  if(condition==3)memory::fail=true;
  if(condition==4)r.section->unsupported=true;
  if(condition==5)r.section->starveLoad=true;
  if(condition==6)r.section->starvePsram=true;
  if(condition==7)memory::starveOnAllocate=true;
  r.renderImageIdle(1);assert(warms==0 && memory::live==0);
  assert(memory::allocations==((condition==3||condition==7)?1:0));
 }
 reset();{EpubReaderActivity r;r.renderImageIdle(0);assert(r.section->loads==0);}
 reset();{EpubReaderActivity r;r.renderImageIdle(1);assert(memory::live==1);}
 assert(memory::live==0);
}
'''
        run_cpp(program, (ROOT / 'src/activities/reader', ROOT / 'lib/Epub', ROOT / 'lib/Memory'))
        header = (ROOT / 'src/activities/reader/EpubReaderActivity.h').read_text()
        self.assertIn('void renderIdle(uint32_t generation) override { renderImageIdle(generation); }', header)
        self.assertIn('freeImagePrewarm();', method(source, 'void EpubReaderActivity::onExit('))
        main = (ROOT / 'src/main.cpp').read_text()
        self.assertIn('#if FREEINK_DEVICE_READPICO || FREEINK_DEVICE_METALIO_EINK4_PLUS\n  // Cancel before', main)


if __name__ == '__main__':
    unittest.main()
