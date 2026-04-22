#include "types.h"
#include "stat.h"
#include "user.h"
#include "fcntl.h"

//파일 끝에 문자열을 추가하는 유저 프로세스
int
main(int argc, char *argv[])
{
  if(argc != 3){
    printf(2, "Usage: append <filename> <string>\n");
    exit();
  }

  //읽기, 쓰기로 열고, 없으면 생성
  int fd = open(argv[1], O_RDWR | O_CREATE);
  if(fd < 0){
    printf(2, "append: cannot open %s\n", argv[1]);
    exit();
  }

  //파일 끝으로 오프셋 이동
  char buf[1];
  while(read(fd, buf, 1) == 1); //1바이트씩 읽어서 EOF까지 이동

  //파일 끝에 문자열 쓰기
  if(write(fd, argv[2], strlen(argv[2])) < 0){
    printf(2, "append: write failed\n");
    close(fd);
    exit();
  }

  close(fd);
  exit();
}
