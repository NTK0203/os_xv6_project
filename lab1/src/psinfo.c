#include "types.h"
#include "stat.h"
#include "user.h"

//정수 형태로 된 프로세스 state 값을 문자열로 전환해주는 함수
static char* s2str(int s){
	switch(s){
		case 0: return "UNUSED"; case 1: return "EMBRYO";
		case 2: return "SLEEPING"; case 3: return "RUNNABLE";
		case 4: return "RUNNING"; case 5: return "ZOMBIE";
	}return "UNKNOWN";
}
int main(int argc, char *argv[]){
	struct procinfo info; //시스템 콜에서 프로세스 정보를 받아올 구조체 선언
	int pid=(argc>=2)?atoi(argv[1]):0; //pid 인자가 존재하면 정수형으로 저장, 없으면 0
	if(get_procinfo(pid,&info)==-1){ //시스템 콜 실패시 에러 처리
		printf(2,"psinfo: failed (pid=%d)\n",pid);
		exit();
	}
	//시스템 콜로 저장된 info 구조체 멤버 값들을 출력
	printf(1,"PID=%d PPID=%d STATE=%s SZ=%d NAME=%s\n",
		info.pid,info.ppid,s2str(info.state),info.sz,info.name);
	exit();
}
