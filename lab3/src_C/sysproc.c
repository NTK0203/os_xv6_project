#include "types.h"
#include "x86.h"
#include "defs.h"
#include "date.h"
#include "param.h"
#include "memlayout.h"
#include "mmu.h"
#include "proc.h"

int
sys_fork(void)
{
  return fork();
}

int
sys_exit(void)
{
  exit();
  return 0;  // not reached
}

int
sys_wait(void)
{
  return wait();
}

int
sys_kill(void)
{
  int pid;

  if(argint(0, &pid) < 0)
    return -1;
  return kill(pid);
}

int
sys_getpid(void)
{
  return myproc()->pid;
}

int
sys_sbrk(void)
{
  int addr;
  int n;

  if(argint(0, &n) < 0)
    return -1;
  addr = myproc()->sz;
  if(growproc(n) < 0)
    return -1;
  return addr;
}

int
sys_sleep(void)
{
  int n;
  uint ticks0;

  if(argint(0, &n) < 0)
    return -1;
  acquire(&tickslock);
  ticks0 = ticks;
  while(ticks - ticks0 < n){
    if(myproc()->killed){
      release(&tickslock);
      return -1;
    }
    sleep(&ticks, &tickslock);
  }
  release(&tickslock);
  return 0;
}

// return how many clock tick interrupts have occurred
// since start.
int
sys_uptime(void)
{
  uint xticks;

  acquire(&tickslock);
  xticks = ticks;
  release(&tickslock);
  return xticks;
}

//커널 함수인 sw_vtop을 호출하여 물리주소와 플래그를 가져오는 시스템콜
int
sys_vtop(void)
{
  void *va; //가상주소 포인터 변수
  uint32_t pa_out_u; //유저 pa_out 변수
  uint32_t flags_out_u; //유저 flags 변수
  uint32_t pa_k; //커널 pa 임시 변수
  uint16_t flags_k; //커널 flags 임시 변수
  
  struct proc *curproc = myproc(); //현재 프로세스 정보 가져오기
  if(curproc == 0)
    return -1;

  //va, pa_out, flags 인자 받아오기
  if(argptr(0, (char**)&va, sizeof(void*)) < 0)
    return -1;
  if(argint(1, (int*)&pa_out_u) < 0)
    return -1;
  if(argint(2, (int*)&flags_out_u) < 0)
    return -1;
  
  //sw_vtop 호출 후 결과 리턴 값 저장
  int result = sw_vtop(curproc->pgdir, curproc->pid, va, &pa_k, &flags_k);
  
  if(result < 0)
    return -1; //페이지 존재 안함. 에러

  //안전하게 커널 임시 변수값을 유저 포인터에 복사
  if(copyout(curproc->pgdir, pa_out_u, (char*)&pa_k, sizeof(pa_k)) < 0)
    return -1;
  if(copyout(curproc->pgdir, flags_out_u, (char*)&flags_k, sizeof(flags_k)) < 0)
    return -1;

  return result; //성공, 1이면 hit, 0이면 miss
}

//ipt를 조회하여 해당 물리 페이지의 pid, va_page, flags 리스트를 max개로 반환하는 시스템콜
int
sys_phys2virt(void)
{
  //인자로 받아올 세개의 변수 선언
  uint pa_page;
  uint user_buffer_addr; //유저 공간 vlist 주소
  int max_entries;
  
  //인자 받아오기
  if(argint(0, (int*)&pa_page) < 0 || 
     argint(1, (int*)&user_buffer_addr) < 0 ||
     argint(2, &max_entries) < 0) {
    return -1;
  }

  uint32_t pfn = (PGROUNDDOWN(pa_page) >> PTXSHIFT); //물리 페이지 번호 계산하여 저장
  
  //최대 값 범위 확인하기
  if(max_entries > MAX_VLIST_ENTRIES)
    max_entries = MAX_VLIST_ENTRIES;
  if(max_entries <= 0)
    return 0;
  
  //커널 함수에서 가져올 vlist 임시 버퍼
  struct vlist temp[MAX_VLIST_ENTRIES];
  
  //해당 로직을 처리해줄 커널 함수로 호출. 리턴값은 엔트리 개수
  int count = ipt_find_by_pfn(pfn, temp, max_entries);
  
  //안전하게 유저 버퍼 vlist 주소에 저장
  if(copyout(myproc()->pgdir, user_buffer_addr, (char*)temp, count * sizeof(struct vlist)) < 0)
    return -1;

  return count; //찾은 엔트리수 반환
}

//IPT COW 체이닝을 확인하기 위한 시스템콜, 임의의 두 가상주소를 같은 pa로 매핑한 후 해당 pa를 리턴(vm.c 내부 구현 커널 함수 호출)
int
sys_test_chain(void)
{
  return k_test_chain();
}
