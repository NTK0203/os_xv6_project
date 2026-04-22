#include "types.h"
#include "fcntl.h"
#include "user.h"

//테스트용 파일을 생성하는 유저 프로세스
int
main(int argc, char *argv[])
{
  int fd;

  if(argc < 2){
    printf(1, "Usage: mk_test_file <filename>\n");
    exit();
  }

  if((fd = open(argv[1], O_CREATE | O_WRONLY)) < 0){
    printf(1, "open error for %s\n", argv[1]);
    exit();
  }

  char buf[513];
  for(int i=1; i<511; i++) buf[i] = 0; //buf 0으로 채우기
  buf[511] = '\n';

  //Direct blocks 채우기
  for(int i = 0; i < 12; i++){
    buf[0] = i % 10 + '0'; //블록마다 첫 글자만 다름
    write(fd, buf, 512);
  }

  //Indirect block의 첫 번째 슬롯 채우기
  char *str = "hello\n";
  write(fd, str, 6);

  close(fd);
  exit();
}
