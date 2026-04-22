#include "types.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "mmu.h"
#include "spinlock.h"

struct tlb_entry sw_tlb[TLB_SIZE]; //tlb 엔트리 배열 전역 변수 선언
struct spinlock tlb_lock; //tlb lock 전역 변수 선언

//tlb 해시 함수
static int
tlb_hash(uint va_page)
{
  return va_page % TLB_SIZE;
}

//tlb 락과 엔트리 배열 유효값을 초기화 하는 함수
void
tlb_init(void)
{
  initlock(&tlb_lock, "tlb_lock");

  acquire(&tlb_lock);
  for(int i=0;i<TLB_SIZE;i++){
    sw_tlb[i].valid = 0;
  }
  release(&tlb_lock);
}

//tlb를 조회하여 pid, va 항목으로 찾는 함수. 리턴값이 1이면 hit, 0이면 miss
int
tlb_lookup(int pid, uint va, uint *pfn_out, uint16_t *flags_out)
{
  uint va_page = PGROUNDDOWN(va) >> PTXSHIFT; //가상 페이지 주소 매핑
  int tlb_idx = tlb_hash(va_page); //인덱스 해시로 매핑
  struct tlb_entry *e; //tlb 엔트리 포인터 변수

  acquire(&tlb_lock);

  e = &sw_tlb[tlb_idx]; //엔트리 배열에서 매핑
  
  //유효성 검사와 pid, va가 일치하면 hit
  if(e->valid && e->pid == pid && e->va_page == va_page){
    //각 값 전달
    if(pfn_out)
      *pfn_out = e->pfn;
    if(flags_out)
      *flags_out = e->flags;
    release(&tlb_lock);
    return 1; //hit
  }
  release(&tlb_lock);
  return 0; //miss
}

//pid, va를 가져와서 TLB에 기록하여 캐시를 추가하는 함수
void
tlb_insert(int pid, uint va, uint pfn, uint16_t flags)
{
  uint va_page = PGROUNDDOWN(va) >> PTXSHIFT; //가상 페이지 주소 매핑
  int tlb_idx = tlb_hash(va_page); //인덱스 해시로 매핑
  struct tlb_entry *e; //tlb 엔트리 포인터 변수
  
  acquire(&tlb_lock);

  e = &sw_tlb[tlb_idx]; //엔트리 배열에서 매핑
  
  //각 엔트리 멤버에 값 저장
  e->valid = 1;
  e->pid = pid;
  e->va_page = va_page;
  e->pfn = pfn;
  e->flags = flags;

  release(&tlb_lock);
}

//TLB 무효화 함수. pid, va를 통해 해당 엔트리를 TLB에서 제거
void
tlb_invalidate(int pid, uint va)
{
  uint va_page = PGROUNDDOWN(va) >> PTXSHIFT; //가상 페이지 주소 매핑
  int tlb_idx = tlb_hash(va_page); //인덱스 해시로 매핑
  struct tlb_entry *e; //tlb 엔트리 포인터 변수

  acquire(&tlb_lock);

  e = &sw_tlb[tlb_idx]; //엔트리 배열에서 매핑
  
  //유효하고, pid, va가 일치하면 무효화
  if(e->valid && e->pid == pid && e->va_page == va_page)
    e->valid = 0;

  release(&tlb_lock);
}
