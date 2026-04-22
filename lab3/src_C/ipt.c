#include "types.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "mmu.h"
#include "proc.h"
#include "x86.h"
#include "spinlock.h"

#define IPT_POOL_SIZE 65536
#define PFN_MAX (PHYSTOP / PGSIZE)

//전역변수 정의
struct ipt_entry *ipt_hash_table[IPT_BUCKETS]; //해시 테이블 전역 변수
struct spinlock ipt_lock; //ipt락 전역 변수
static struct ipt_entry *ipt_freelist; //ipt freelist 전역 변수
static struct ipt_entry ipt_pool[IPT_POOL_SIZE]; //ipt 엔트리 정적 풀 전역 변수
static int pfn_refcounts[PFN_MAX]; //pfn 별 참조 횟수를 담은 전역 변수

int ipt_flag = 0;

//해시 값을 매핑하는 함수
static int ipt_hash(uint32_t pfn){
  return pfn%IPT_BUCKETS;
}

//ipt 락과 해시 테이블, 프리리스트를 초기화하는 함수. 메인 함수에서 초기화된다.
void
ipt_init(void){
  struct ipt_entry *e;
  initlock(&ipt_lock, "ipt_lock");
  
  for(int i=0;i<IPT_BUCKETS;i++){
    ipt_hash_table[i] = 0;
  }
  ipt_freelist = 0;
  //ipt_pool 배열 엔트리를 freelist에 배치
  for(e=ipt_pool;e<&ipt_pool[IPT_POOL_SIZE];e++){
    e->next = ipt_freelist;
    ipt_freelist = e;
  }
  //refcounts 배열 초기화
  for(int i=0;i<PFN_MAX;i++)
    pfn_refcounts[i] = 0;
  ipt_flag = 1;
}

//freelist에서 새 엔트리를 할당하여 엔트리주소를 리턴하는 함수.
static struct ipt_entry*
ipt_alloc(void)
{
  struct ipt_entry *e; //ipt 엔트리를 담을 포인터 변수
  acquire(&ipt_lock);
  e = ipt_freelist;

  //freelist에서 엔트리 할당
  if(e){
    ipt_freelist = e->next;
    e->next = 0;
  }
  release(&ipt_lock);
  return e;
}

//ipt 엔트리 멤버를 초기화하고 프리리스트로 환원하는 함수
static void
ipt_free(struct ipt_entry *e)
{
  if(!e)
    return;
  
  //엔트리 멤버 초기화
  e->pfn = 0;
  e->pid = 0;
  e->va = 0;
  e->flags = 0;
  e->refcnt = 0;
  
  acquire(&ipt_lock);
  e->next = ipt_freelist; //ipt 프리리스트 헤드부분으로 환원
  ipt_freelist = e;
  release(&ipt_lock);
}

//ipt 풀에서 프리리스트 ipt를 할당하고 엔트리 정보를 채워 해시 버킷에 할당하는 함수
void
ipt_insert(uint32_t pfn, uint32_t pid, uint32_t va, uint16_t flags)
{
  if(ipt_flag == 0 || pid <= 0) //ipt 활성화 플래그, pid 값 확인
    return;

  struct ipt_entry *e;
  int hash_index;
  
  //풀에서부터 프리리스트 ipt 할당
  if((e = ipt_alloc()) == 0){
    panic("ipt_insert: ipt_pool is full");
    return;
  }
  
  //엔트리 정보 저장
  e->pfn = pfn;
  e->pid = pid;
  e->va = va;
  e->flags = (flags & 0xFFF); //하위 12비트만 사용
  
  acquire(&ipt_lock);

  //해시 기반으로 버킷을 찾아 체인 맨 앞 삽입
  hash_index = ipt_hash(pfn);
  e->next = ipt_hash_table[hash_index];
  ipt_hash_table[hash_index] = e;
  
  pfn_refcounts[pfn]++; //참조 카운트 1 증가

  release(&ipt_lock);
}

//해당 pfn, pid, va에 일치하는 ipt를 찾아서 해시테이블에서 제거하고 ipt를 해제하는 함수를 호출하여 제거하는 함수.
int ipt_remove(uint32_t pfn, uint32_t pid, uint32_t va)
{
  if(ipt_flag == 0 || pid <= 0) //ipt 활성화 플래그, pid 값 확인
    return -1;

  int hash_idx; //해시 테이블 인덱스 번호 변수
  struct ipt_entry *prev = 0; //이전 엔트리 포인터 변수
  struct ipt_entry *e; //현재 엔트리 포인터 변수

  acquire(&ipt_lock);
  hash_idx = ipt_hash(pfn); //해시값으로 인덱스 찾아 저장
  e = ipt_hash_table[hash_idx]; //해시 테이블에서 엔트리 찾기
  
  //체이닝 순회
  while(e){
    //모든 값이 일치하면 ipt 제거 수행
    if(e->pfn == pfn && e->pid == pid && e->va == va){
      if(prev)
        prev->next = e->next;
      else
        ipt_hash_table[hash_idx] = e->next;
      
      release(&ipt_lock);
      
      ipt_free(e); //ipt 해제
      
      pfn_refcounts[pfn]--; //참조 카운트 1 감소
      return pfn_refcounts[pfn]; //성공, 참조카운트 횟수 반환
    }
    prev = e;
    e = e->next;
  }
  release(&ipt_lock);
  return -1; //실패
}

//phys2virt에서 사용할 함수. pfn을 통해 pid,va쌍을 모두 찾아서 buffer에 저장하고 찾은 엔트리 수를 리턴.
int
ipt_find_by_pfn(uint32_t pfn, struct vlist *buffer, int max_entries)
{
  int hash_idx; //해시 인덱스 번호 변수
  struct ipt_entry *e; //엔트리 구조체 포인터 변수
  int count = 0; //반환할 엔트리 개수
  
  //ipt 준비 플래그 활성화 여부 확인
  if(ipt_flag == 0)
    return 0;

  acquire(&ipt_lock);

  hash_idx = ipt_hash(pfn); //해시로 인덱스 계산
  e = ipt_hash_table[hash_idx]; //해시테이블에서 엔트리 찾아 저장
  
  //엔트리를 순회하며 매치되는 pfn을 찾고 버퍼에 값 전달
  while(e){
    if(e->pfn == pfn){
      if(count < max_entries){
        buffer[count].pid = e->pid;
        buffer[count].va_page = e->va;
        buffer[count].flags = e->flags;
        count++;
      }
      else
        break;
    }
    e = e->next;
  }
  release(&ipt_lock);
  return count; //엔트리 개수 리턴
}
