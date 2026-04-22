#include "types.h"
#include "x86.h"
#include "defs.h"
#include "date.h"
#include "param.h"
#include "memlayout.h"
#include "mmu.h"
#include "proc.h"
#include "spinlock.h"

//kalloc.c에 선언된 kmem 구조체를 사용하기 위한 선언
extern struct{
  struct spinlock lock;
  int use_lock;
  struct run *freelist;
} kmem;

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

//유저 공간 버퍼 주소와 최대 엔트리 수를 인자로 받아 프레임 사용 정보를 구조체 배열 형태로 다시 사용자 버퍼 공간에 복사하는 함수, 리턴은 성공 시, 복사한 엔트리 개수를 반환, 실패 시 -1
int
sys_dump_physmem_info(void)
{
  char *user_addr; //유저 공간 버퍼 시작주소를 담을 포인터 변수
  int max_entries; //유저 인자로 받을 프레임 최대 엔트리 수 변수
  
  if(argptr(0,&user_addr,1)<0 || argint(1,&max_entries)<0) //유저 공간 인자 받기
    return -1; //인자 파싱 실패
  
  max_entries = (max_entries>PFNNUM) ? PFNNUM : max_entries; //최대 테이블 크기보다 크다면 제한
  
  acquire(&kmem.lock); //동기화를 위한 락 획득
  //안전하게 커널 공간 값을 유저 공간으로 복
  if(copyout(myproc()->pgdir, (uint)user_addr, physframe_info_table, sizeof(struct physframe_info) *max_entries)<0){
    release(&kmem.lock); //락 해제
    return -1; //실패 처리
  }
  release(&kmem.lock); //락 해제
  return max_entries; //복사한 엔트리 수 반환
}
