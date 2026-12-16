#include "../Source/dsp/WaveformMonitor.h"
#include <cassert>
int main(){
 WaveformMonitor m; WaveformMonitor::Envelope e;
 assert(!m.beginBlock()); m.enable(true); assert(m.beginBlock());
 for(unsigned i=0;i<WaveformMonitor::bucketSamples;++i)m.sample(-0.8f,0.4f,-0.1f,0.2f);
 assert(m.pop(e)); assert(e.inputMin==-0.8f&&e.inputMax==0.4f&&e.outputMin==-0.1f&&e.outputMax==0.2f);
 assert(!m.pop(e)); auto gen=e.generation; m.enable(false); assert(!m.beginBlock()); m.enable(true); assert(m.beginBlock());
 for(unsigned i=0;i<WaveformMonitor::capacity+8;++i)
   for(unsigned j=0;j<WaveformMonitor::bucketSamples;++j)m.sample(-1,1,-0.5f,0.5f);
 unsigned n=0; while(m.pop(e)){assert(e.generation!=gen);++n;} assert(n==WaveformMonitor::capacity);
 for(unsigned j=0;j<WaveformMonitor::bucketSamples;++j)m.sample(0,0,0,0);
 assert(m.pop(e)); assert(!m.pop(e));
}
