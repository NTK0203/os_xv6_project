#include "types.h"
#include "x86.h"
#include "defs.h"
#include "date.h"
#include "param.h"
#include "memlayout.h"
#include "mmu.h"
#include "proc.h"
#include "spinlock.h" //ptable에서 사용할 spinlock 구조체를 위해 선언

//sys_get_procinfo에서 사용할 lock과 proc을 담은 ptable 구조체 타입 정의
struct ptable {
  struct spinlock lock; //ptable에 cpu 동시 접근을 방지하기 위한 lock 변수
  struct proc proc[NPROC]; //모든 프로세스의 정보를 담은 구조체 배열
};
extern struct ptable ptable; //proc.c에 존재하는 외부 변수 ptable을 선언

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

int
sys_settickets(void)
{
  int tickets; //사용자로부터 받을 tickets 값을 담을 변수
  int end_ticks; //사용자로부터 받을 end_ticks 값을 담을 변수
  struct proc *p = myproc(); //현재 실행중인 프로세스의 proc 구조체 포인터 변수

  //티켓 인자 받아오기
  if(argint(0,&tickets)<0)
    return -1;
  if(argint(1,&end_ticks)<0)
    return -1;

  //티켓 값이 1보다 작거나 STRIDE_MAX보다 클 시, 실패 처리
  if(tickets<1 || tickets>STRIDE_MAX)
    return -1;
  
  acquire(&ptable.lock);
  //티켓 값과 티켓 값으로부터 계산된 stride 값 넣기
  p->tickets = tickets;
  p->stride = STRIDE_MAX/tickets;
  
  //end_ticks값이 1이상이 아니라면 무시
  if(end_ticks>0)
    p->end_ticks = end_ticks;

  release(&ptable.lock);

  return 0;
}
