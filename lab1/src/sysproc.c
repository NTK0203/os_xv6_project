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

//인자 값과 메시지를 함께 출력하고 인자의 두 배를 반환하는 함수
int
sys_hello_number(void){
	int n; //인자를 담을 변수
	if(argint(0, &n)<0)
		return 1;
	cprintf("Hello, xv6! Your number is %d\n",n);
	return n*2;
}

//sys_get_procinfo 함수에서 사용할 구조체 선언
struct k_procinfo{
	int pid, ppid, state; //프로세스 ID, 부모 프로세스 ID, 프로세스 상태
	uint sz; //프로세스 메모리 크기
	char name[16]; //프로세스 이름
};

//pid를 읽어와서 해당 프로세스의 정보를 가져오는 함수
int sys_get_procinfo(void){
	int pid; //사용자 인자로 받은 프로세스 ID 변수
	char *uaddr; //유저 버퍼 시작 주소
	struct proc *p, *t; //ptable 순회 포인터, 찾은 프로세스 주소 포인터
	struct k_procinfo kinfo; //커널 내 사용할 프로세스 정보 구조체 변수

	//pid와 유저 주소 인자를 받아오기
	if(argint(0,&pid) <0)
		return -1;
	if(argptr(1,&uaddr,sizeof(struct k_procinfo))<0)
		return -1;

	acquire(&ptable.lock); //ptable 접근 전에 cpu lock 설정
	if(pid<=0)
		t=myproc(); //pid가 0이하면 자기 자신 프로세스 가져오기
	else{
		t=0; //default 값으로 0 설정
		for(p=ptable.proc;p<&ptable.proc[NPROC];p++) //proc 구조체 포인터 p로 순회
			if(p->pid==pid){
				t=p;
				break;
			}
	}
	//프로세스를 찾지 못했거나 찾은 프로세스 상태가 UNUSED면 락 해제 후 실패 반환
	if(t==0||(t->state==UNUSED)){
		release(&ptable.lock);
		return -1;
	}
	//직접 구현부분===========
	//kinfo 구조체에 받아온 프로세스 테이블 값 전달
	kinfo.pid=t->pid;
	kinfo.state=t->state;
	kinfo.sz=t->sz;
	if(t->parent){
		kinfo.ppid=t->parent->pid;
	}else{ //ppid가 없다면 0으로 설정
		kinfo.ppid=0;
	}
	strncpy(kinfo.name,t->name,sizeof(kinfo.name));
	release(&ptable.lock);
	//=========================
	//유저 공간으로 복사
	if(copyout(myproc()->pgdir,(uint)uaddr,(void*)&kinfo,sizeof(kinfo))<0)
		return -1;
	return 0;
}
