#include "types.h"
#include "stat.h"
#include "user.h"
#include "fcntl.h"

static void
usage(void) {
  printf(1, "usage: memstress [-n pages] [-t ticks] [-w]\n");
  exit();
}

int
main(int argc, char *argv[])
{
  //인자가 하나만 들어오면 usage() 출력
  if(argc == 1){
    usage();
  }

  // 옵션 처리 변수
  int pages = 10; //-n 옵션 - 할당할 페이지 수 (default 10)
  int hold_ticks = 200; //-t 옵션 - 유지할 tick 수
  int do_write = 0; //-w 옵션 - 쓰기 옵션 여부 (쓰기 옵션 안함: 0, 쓰기 옵션 함: 1)

  //옵션 처리 반복문
  for(int i=1;i<argc;i++){
    if(strcmp(argv[i],"-n") == 0){ //-n 옵션 처리
      if(++i<argc)
	pages = atoi(argv[i]);
      else
	usage();
    }
    else if(strcmp(argv[i],"-t") == 0){ //-t 옵션 처리
      if(++i<argc)
        hold_ticks = atoi(argv[i]);
      else
	usage();
    }
    else if(strcmp(argv[i], "-w") == 0){ //-w 옵션 처리
      do_write = 1;
    }
    else{
      usage();
    }
  }

  int pid = getpid();
  printf(1, "[memstress] pid=%d pages=%d hold=%d ticks write=%d\n",pid, pages, hold_ticks, do_write);

  int inc = pages * 4096; 
  char *base = sbrk(inc);
  if (base == (char*)-1) {
    printf(1, "[memstress] sbrk failed\n");
    exit();
  }

  if (do_write) {
    for (int p = 0; p < pages; p++) {
      base[p*4096] = (char)(p & 0xff);
    }
  }

  sleep(hold_ticks);

  printf(1, "[memstress] pid=%d done\n", pid);
  exit();
}
