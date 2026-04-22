#include "types.h"
#include "stat.h"
#include "user.h"
#include "fs.h"

int
main(int argc, char *argv[])
{
  //직접, 간접주소 배열 선언
  uint direct_addrs[NDIRECT + 1];
  uint indirect_addrs[NINDIRECT];
  
  //잘못된 인자 개수 처리
  if(argc != 2){
    printf(2, "Usage: print_addr <filename>\n");
    exit();
  }

  //커널 버퍼를 0으로 초기화
  memset(direct_addrs, 0, sizeof(direct_addrs));
  memset(indirect_addrs, 0, sizeof(indirect_addrs));

  //주소를 가져오는 시스템콜 호출
  if(get_file_addrs(argv[1], direct_addrs, indirect_addrs) < 0){
    printf(2, "print_addr: failed to get addrs for %s\n", argv[1]);
    exit();
  }

  //Direct 블록 주소 출력
  for(int i = 0;i < NDIRECT;i++){
    if(direct_addrs[i] == 0)
      continue; //할당되지 않은 블록은 건너뜀
    printf(1, "addr[%d] : %x\n", i, direct_addrs[i]);
  }

  //Indirect 블록 포인터 저장
  uint indirect_ptr = direct_addrs[NDIRECT];
  if(indirect_ptr == 0)
    exit();

  //간접 블록 포인터 자체의 주소 출력
  printf(1, "addr[%d] : %x (INDIRECT POINTER)\n", NDIRECT, indirect_ptr);
  
  for(int i = 0; i < NINDIRECT; i++){
    if(indirect_addrs[i] == 0)
      continue; //할당되지 않은 블록은 건너뜀
      
    //논리 블록 번호(bn)와 실제 주소 출력
    int logical_bn = NDIRECT + i;
    printf(1, "addr[%d] -> [%d] (bn : %d) : %x\n", NDIRECT, i, logical_bn, indirect_addrs[i]);
  }

  exit();
}
