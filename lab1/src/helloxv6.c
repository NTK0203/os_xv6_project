#include "types.h"
#include "stat.h"
#include "user.h"

int main(int argc, char* argv[]){
	int res=hello_number(5); //인자*2의 값이 res에 저장
	printf(1,"hello_number(5) returned %d\n",res);
	//추가 테스트: 음수 인자 호출 예시
	//int res2=hello_number(-7);
	//printf(1,"hello_number(-7) returned %d\n",res2);
	exit();
}
