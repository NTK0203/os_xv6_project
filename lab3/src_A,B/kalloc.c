// Physical memory allocator, intended to allocate
// memory for user processes, kernel stacks, page table pages,
// and pipe buffers. Allocates 4096-byte pages.

#include "types.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "mmu.h"
#include "spinlock.h"
#include "proc.h"

void freerange(void *vstart, void *vend);
extern char end[]; // first address after kernel loaded from ELF file
                   // defined by the kernel linker script in kernel.ld

struct run {
  struct run *next;
};

struct {
  struct spinlock lock;
  int use_lock;
  struct run *freelist;
} kmem;

//새로 정의한 구조체 전역 변수 선언
struct physframe_info physframe_info_table[PFNNUM];

// Initialization happens in two phases.
// 1. main() calls kinit1() while still using entrypgdir to place just
// the pages mapped by entrypgdir on free list.
// 2. main() calls kinit2() with the rest of the physical pages
// after installing a full page table that maps them on all cores.
void
kinit1(void *vstart, void *vend)
{
  initlock(&kmem.lock, "kmem");
  kmem.use_lock = 0;
  freerange(vstart, vend);
}

void
kinit2(void *vstart, void *vend)
{
  //물리 프레임 번호 초기화
  for (int i=0;i<PFNNUM;i++){
    physframe_info_table[i].frame_index = i;
  }
  freerange(vstart, vend);
  kmem.use_lock = 1;
}

void
freerange(void *vstart, void *vend)
{
  char *p;
  p = (char*)PGROUNDUP((uint)vstart);
  for(; p + PGSIZE <= (char*)vend; p += PGSIZE)
    kfree(p);
}
//PAGEBREAK: 21
// Free the page of physical memory pointed at by v,
// which normally should have been returned by a
// call to kalloc().  (The exception is when
// initializing the allocator; see kinit above.)
void
kfree(char *v)
{
  struct run *r;

  if((uint)v % PGSIZE || v < end || V2P(v) >= PHYSTOP)
    panic("kfree");

  // Fill with junk to catch dangling refs.
  memset(v, 1, PGSIZE);
  
  if(kmem.use_lock)
    acquire(&kmem.lock);
  
  //수정한 부분 시작
  if(kmem.use_lock){
    int frame_index = V2P(v)/PGSIZE; //가상 주소로부터 물리 프레임 번호 계산
    if(frame_index<PFNNUM){
      struct physframe_info *pf_info = &physframe_info_table[frame_index]; //페이지 프레임에 접근할 포인터에 주소 할당
      pf_info->allocated = 0; //각 구조체 멤버 정보 초기화
      pf_info->pid = -1;
      pf_info->start_tick = 0;
    }
  }
  //수정한 부분 끝

  r = (struct run*)v;
  r->next = kmem.freelist;
  kmem.freelist = r;
  if(kmem.use_lock)
    release(&kmem.lock);
}

// Allocate one 4096-byte page of physical memory.
// Returns a pointer that the kernel can use.
// Returns 0 if the memory cannot be allocated.
char*
kalloc(void)
{
  struct run *r;

  if(kmem.use_lock)
    acquire(&kmem.lock);
  r = kmem.freelist;
  
  if(r){
    kmem.freelist = r->next;
  
  //수정한 부분 시작
  if(kmem.use_lock){
    int frame_index = V2P((char*)r)/PGSIZE; //가상주소로부터 물리 프레임 번호 계산
    if(frame_index<PFNNUM){
      struct physframe_info *pf_info = &physframe_info_table[frame_index]; //페이지 프레임에 접근할 포인터에 주소 할당
      pf_info->allocated = 1; //할당됨

      if(myproc()) //프로세스 PID가 존재하면 그 값을 넣고, 없다면 -1
        pf_info->pid = myproc()->pid;
      else
        pf_info->pid = -1;
      
      acquire(&tickslock); //ticks 변수에 락을 걸어 보호
      pf_info->start_tick = ticks;
      release(&tickslock);
      }
    }
  }
  //수정한 부분 끝

  if(kmem.use_lock)
    release(&kmem.lock);

  if(r)
   memset((char*)r, 5, PGSIZE);
  return (char*)r;
}
