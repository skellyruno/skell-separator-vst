#include "../Source/dsp/FileAuditionQueue.h"
#include <cassert>
#include <thread>
#include <chrono>
#include <iostream>
static void basic(){
 FileAuditionQueue q; FileAuditionQueue::Frame f{},out{};
 q.configure(3,48000); const auto a=q.generation();
 f.generation=a; f.index=0; f.original={0.25f,-0.5f}; f.processed={0.1f,-0.2f};
 assert(q.push(f)); assert(!q.consume(out,a)); q.play(); assert(q.consume(out,a)); assert(out.original[0]==0.25f&&out.processed[1]==-0.2f&&q.currentPosition()==1);
 f.index=1; assert(q.push(f)); q.seek(2); const auto b=q.generation(); assert(a!=b); assert(!q.push(f)); q.discardStale(b);
 f.generation=b; f.index=2; assert(q.push(f)); assert(q.consume(out,b)); assert(!q.isPlaying()&&q.currentPosition()==3);
 q.seek(2); q.setLoop(true); const auto c=q.generation(); q.play(); f.generation=c; assert(q.push(f)); assert(q.consume(out,c)&&q.isPlaying()&&q.currentPosition()==0);
 q.pause(); q.configure(10000,48000); const auto d=q.generation(); f.generation=d; q.discardStale(d);
 for(unsigned i=0;i<FileAuditionQueue::capacity;++i){f.index=i;assert(q.push(f));}
 assert(q.freeFrames()==0&&!q.push(f)); q.play(); for(unsigned i=0;i<FileAuditionQueue::capacity;++i){assert(q.consume(out,d));assert(out.index==i);}
 assert(q.freeFrames()==FileAuditionQueue::capacity&&!q.consume(out,d)); q.pause();
}

static void loopTransitions(){
 FileAuditionQueue q; FileAuditionQueue::Frame f{},out{};
 q.configure(4,48000); q.setLoop(true); q.play();
 auto r=q.request(); assert(r.loop&&r.index==0);
 // Prefetch multiple loop wraps, consume one frame, then change policy.
 for(int i=0;i<12;++i){f.index=i%4;f.generation=r.generation;assert(q.push(f));}
 assert(q.consume(out,r.generation)&&out.index==0);
 q.setLoop(false); auto next=q.request(); assert(next.generation!=r.generation&&!next.loop&&next.index==1);
 assert(q.isPlaying()&&q.currentPosition()==1);
 f.index=1;f.generation=next.generation;assert(q.push(f));
 q.discardStale(r.generation); // stale token must not discard fresh frames
 q.discardStale(next.generation);
 assert(q.consume(out,next.generation)&&out.index==1);
 for(int i=2;i<4;++i){f.index=i;assert(q.push(f));assert(q.consume(out,next.generation)&&out.index==i);}
 assert(!q.isPlaying()&&q.currentPosition()==4);
 q.play();assert(!q.isPlaying());
 q.seek(0);q.setLoop(true);r=q.request();q.play();
 for(int i=0;i<12;++i){f.index=i%4;f.generation=r.generation;assert(q.push(f));assert(q.consume(out,r.generation)&&out.index==i%4);}
 assert(q.isPlaying()&&q.currentPosition()==0);
}
static void threaded(){
 FileAuditionQueue q; q.configure(137,48000);q.setLoop(true);q.play();
 std::atomic<bool> quit{false}; std::atomic<unsigned> consumed{0};
 std::thread producer([&]{
   auto r=q.request(); auto i=r.index;
   while(!quit.load(std::memory_order_acquire)){
     auto latest=q.request();if(latest.generation!=r.generation){r=latest;i=r.index;}
     if(i==q.duration()){if(r.loop)i=0;else{std::this_thread::yield();continue;}}
     FileAuditionQueue::Frame f{};f.generation=r.generation;f.index=i;f.original[0]=static_cast<float>(i);
     if(q.push(f))++i;else std::this_thread::yield();
   }
 });
 std::thread consumer([&]{
   while(!quit.load(std::memory_order_acquire)){
     auto gen=q.generation();q.discardStale(gen);FileAuditionQueue::Frame f{};
     for(int i=0;i<128;++i){if(!q.consume(f,gen))break;assert(f.generation==gen&&f.index>=0&&f.index<137&&f.original[0]==static_cast<float>(f.index));++consumed;}
     std::this_thread::yield();
   }
 });
 for(int i=0;i<20000;++i){q.seek(i%137);q.setLoop((i%3)!=0);if(i%7==0)q.pause();else q.play();if(i%32==0)std::this_thread::yield();}
 // Final coherent seek must make forward progress after intense churn.
 q.pause();q.setLoop(false);q.seek(0);q.play();
 const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
 while(q.currentPosition()!=137&&std::chrono::steady_clock::now()<deadline)std::this_thread::yield();
 assert(q.currentPosition()==137&&!q.isPlaying());quit.store(true,std::memory_order_release);producer.join();consumer.join();
 std::cout<<"20000 concurrent transport commands; consumed "<<consumed.load()<<" frames; final EOF passed\n";
}
int main(){basic();loopTransitions();threaded();}
