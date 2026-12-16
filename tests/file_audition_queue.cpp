#include "../Source/dsp/FileAuditionQueue.h"
#include <cassert>
int main(){
 FileAuditionQueue q; FileAuditionQueue::Frame f{},out{};
 q.configure(3,48000); const auto a=q.generation();
 f.generation=a; f.index=0; f.original={0.25f,-0.5f}; f.processed={0.1f,-0.2f};
 assert(q.push(f)); assert(!q.consume(out,a)); q.play(); assert(q.consume(out,a)); assert(out.original[0]==0.25f&&out.processed[1]==-0.2f&&q.currentPosition()==1);
 f.index=1; assert(q.push(f)); q.seek(2); const auto b=q.generation(); assert(a!=b); assert(!q.push(f)); q.discardStale(b);
 f.generation=b; f.index=2; assert(q.push(f)); assert(q.consume(out,b)); assert(!q.isPlaying()&&q.currentPosition()==3);
 q.seek(2); const auto c=q.generation(); q.setLoop(true); q.play(); f.generation=c; assert(q.push(f)); assert(q.consume(out,c)&&q.isPlaying()&&q.currentPosition()==0);
 q.pause(); q.configure(10000,48000); const auto d=q.generation(); f.generation=d; q.discardStale(d);
 for(unsigned i=0;i<FileAuditionQueue::capacity;++i){f.index=i;assert(q.push(f));}
 assert(q.freeFrames()==0&&!q.push(f)); q.play(); for(unsigned i=0;i<FileAuditionQueue::capacity;++i){assert(q.consume(out,d));assert(out.index==i);}
 assert(q.freeFrames()==FileAuditionQueue::capacity&&!q.consume(out,d)); q.pause();
}
