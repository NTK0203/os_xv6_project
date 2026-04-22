#include "types.h"
#include "stat.h"
#include "user.h"
#include "fcntl.h"

#define MAX_FRINFO 60000 

static void
usage(void)
{
    printf(1, "usage: memdump [-a] [-p PID]\n");
    exit();
}

int main(int argc, char *argv[])
{
    if (argc == 1)
        usage();

    // 옵션 처리 변수
    int show_all = 0; //-a 옵션 - 0이면 옵션 안함, 1이면 옵션 선택
    int filter_pid = -1; // -p 옵션 - 특정 PID 값

    //옵션 처리 반복문
    for(int i=1;i<argc;i++){
        if(strcmp(argv[i],"-a") == 0){ //-a 옵션 처리
	    show_all = 1;
	}
	else if(strcmp(argv[i],"-p") == 0){ //-p 옵션 처리 입력받은 pid를 넣기
	    if(++i<argc)
	        filter_pid = atoi(argv[i]);
	    else
	        usage();
	}
	else{  //옵션과 다른 값이 들어올 시, usage 출력
            usage();
	}
    }

    static struct physframe_info buf[MAX_FRINFO];
    int n = dump_physmem_info((void *)buf, MAX_FRINFO);
    if (n < 0)
    {
        printf(1, "memdump: dump_physmem_info failed\n");
        exit();
    }

    printf(1, "[memdump] pid=%d\n", getpid());
    printf(1, "[frame#]\t[alloc]\t[pid]\t[start_tick]\n");

    
    for (int i=0;i<n;i++) {
	if(filter_pid != -1){ // -p 옵션이 지정되었지만 pid가 같지 않으면 continue
	    if(buf[i].pid != filter_pid)
                continue;
	}
	else if(!show_all && !buf[i].allocated) // 옵션이 없지만 할당된 상태가 아니라면 continue
	    continue;

        printf(1, "%d\t\t%d\t%d\t%d\n",
            buf[i].frame_index, buf[i].allocated,
            buf[i].pid, buf[i].start_tick);
    }
    
    exit();
}
