#include "types.h"
#include "stat.h"
#include "user.h"
#include "mmu.h"
#include "param.h"

static int test_passed = 0; //테스트 성공 변수
static int test_failed = 0; //테스트 실패 변수

//전체 테스트 성공 여부 확인 함수
void
check(int condition, char *msg)
{
    if (condition) {
        printf(1, "  [성공] %s\n", msg);
        test_passed++;
    } else {
        printf(1, "  [실패] %s\n", msg);
        test_failed++;
    }
}

//플래그 출력 함수
void
print_flags(uint16_t flags)
{
    if(flags & PTE_P) printf(1, " P");
    if(flags & PTE_W) printf(1, " W");
    if(flags & PTE_U) printf(1, " U");
}

//test1: tlb 히트율, 미스율 검사와 유효성 검사
//1-1에서는 힙페이지를 할당하여 할당 성공을 확인하고, 1-2, 1-3 vtop을 동일한 pa로 두번 호출하여 처음엔 miss, 두번째는 hit를 확인
//1-4, 1-5 힙페이지를 해제하고 해제된 TLB에 대해 무효화가 되었는지 확인
void
test_1_tlb_hit_miss_and_invalidation(void)
{
    printf(1, "\n--- [시나리오 1] TLB Hit/Miss 및 'munmap' 무효화 검증 ---\n");
    uint16_t flags;
    char *mem;
    int res;
    uint32_t pa;

    printf(1, " (1-1) 힙 페이지 1개 할당 (VA_A)\n");
    mem = sbrk(PGSIZE);
    check(mem != (char*)-1, "sbrk 할당 성공");
    if(mem == (char*)-1) return;

    printf(1, " (1-2) vtop 첫번째 호출 (TLB Miss 검증)\n");
    res = vtop(mem, &pa, &flags);
    check(res == 0, "TLB Miss 발생 (정상)");

    printf(1, " (1-3) vtop 두번째 호출 (TLB Hit 검증)\n");
    res = vtop(mem, &pa, &flags);
    check(res == 1, "TLB Hit 발생 (캐시 성공)");

    printf(1, " (1-4) 힙 페이지 해제 (munmap/deallocuvm 트리거)\n");
    sbrk(-PGSIZE);
    printf(1, " (1-5) vtop 세번째 호출 (TLB 무효화 검증)\n");
    res = vtop(mem, &pa, &flags);
    check(res < 0, "페이지 접근 실패 (무효화 성공)");
}

//test2: vtop 플래그 권한 확인
//2-1 : 코드영역의 권한 검증, print_flags의 함수 주소로 호출 P U W 확인
//2-2 : 힙영역의 권한 검증, sbrk()로 힙 할당 호출 P U W 확인
//2-3 : 힙 쓰기시도, A를 작성하여 W=1 플래그가 일치하는지 확인
//2-4 : 커널영역 권한 검증, KERNBASE 주소로 호출하여 U=0 또는 매핑 실패 확인
void
test_2_permission_flags(void)
{
    printf(1, "\n--- [시나리오 2] vtop 권한 플래그 검증 ---\n");
    uint16_t flags;
    char *mem;
    uint32_t pa;

    printf(1, " (2-1) 코드 영역(Text) 권한 검증\n");
    vtop((void*)print_flags, &pa, &flags);
    check((flags & PTE_P) && (flags & PTE_U) && (flags & PTE_W), "코드 영역 (P, U, W) 확인 (xv6 기본값)");

    printf(1, " (2-2) 힙 영역(Heap) 권한 검증\n");
    mem = sbrk(PGSIZE);
    vtop(mem, &pa, &flags);
    check((flags & PTE_P) && (flags & PTE_U) && (flags & PTE_W), "힙 영역 (P, U, W) 확인");
    
    printf(1, " (2-3) 힙 영역 실제 쓰기 시도\n");
    mem[0] = 'A';
    check(mem[0] == 'A', "힙 영역 쓰기 성공");
    sbrk(-PGSIZE);

    printf(1, " (2-4) 커널 영역(Kernel) 접근 검증\n");
    int res = vtop((void*)0x80000000, &pa, &flags);
    check(res < 0, "커널 영역 접근 실패 (정상)");
}

//test3: ipt 체이닝과 COW 검증
//3-1: 테스트를 위해 넣어둔 test_chain 시스템콜을 호출하여 하나의 PFN에서 두개의 VA를 매핑하여 insert를 두번 호출해 체이닝을 형성
//3-2: phys2virt의 리턴값은 엔트리 개수를 반환하므로 위 체이닝이 형성됐다면 2개가 반환되면 성공
void
test_3_ipt_chaining(void)
{
    printf(1, "\n--- [시나리오 3] IPT 체이닝(COW) 검증 (pfind N개) ---\n");
    struct vlist results[MAX_VLIST_ENTRIES];
    int pa, count;

    printf(1, " (3-1) sys_test_chain() 호출 (1 PFN -> 2 VAs 생성)\n");
    pa = test_chain();
    check(pa > 0, "커널이 공유 페이지(PA) 생성");
    if(pa <= 0) return;

    printf(1, " (3-2) pfind(PA) 호출 (체인 검증)\n");
    count = phys2virt(pa, results, MAX_VLIST_ENTRIES);
    check(count == 2, "pfind가 2개의 체인된 매핑을 찾음");
    if(count == 2) {
        check(results[0].va_page == 0x70000000 || results[0].va_page == 0x60000000, "  -> VA 1 확인");
        check(results[1].va_page == 0x70000000 || results[1].va_page == 0x60000000, "  -> VA 2 확인");
    }
}

//test4: ipt 생명주기 확인(pfind)
//4-1: sbrk로 페이지를 할당하고 pfind로 찾아내어 매핑한 값이 1개인지 확인하여 pfind 결과 pid, va, flags 검증
//4-2: 자식프로세스 fork/exit를 통한 exit 정리 검증
//4-3: 자식프로세스 pfind 호출로 매핑 값이 0을 반환하는지 확인
void
test_4_ipt_lifecycle(void)
{
    printf(1, "\n--- [시나리오 4] IPT 생명주기 검증 (pfind 1개/0개) ---\n");
    struct vlist results[MAX_VLIST_ENTRIES];
    uint pa, pa_child;
    uint16_t flags;
    int fd[2], child_pid, count;

    printf(1, " (4-1) 힙 페이지 1개 할당 (pfind 1개 검증)\n");
    char *mem = sbrk(PGSIZE);
    vtop(mem, &pa, &flags);
    count = phys2virt(pa, results, MAX_VLIST_ENTRIES);
    
    if (count == 1) {
        check(1, "pfind가 1개의 매핑을 찾음");
        check(results[0].pid == getpid(), "  -> PID 일치 검증");
        check(results[0].va_page == (uint)mem, "  -> VA 일치 검증");
        check(results[0].flags == flags, "  -> Flags 일치 검증 (vtop 비교)");
    } else {
        check(0, "pfind가 1개의 매핑을 찾음 (실패)");
    }

    printf(1, " (4-2) 자식 프로세스 fork/exit (exit 정리 검증)\n");
    pipe(fd);
    child_pid = fork();

    if(child_pid == 0) {
        close(fd[0]);
        char *mem_child = sbrk(PGSIZE);
        vtop(mem_child, &pa_child, &flags);
        write(fd[1], &pa_child, sizeof(pa_child));
        close(fd[1]);
        exit();
    } else {
        close(fd[1]);
        wait();
        read(fd[0], &pa_child, sizeof(pa_child));
        close(fd[0]);
        printf(1, " (4-3) pfind(자식 PA) 호출 (pfind 0개 검증)\n");
        count = phys2virt(pa_child, results, MAX_VLIST_ENTRIES);
        check(count == 0, "pfind가 0개의 매핑을 찾음 (exit 정리 성공)");
    }
    sbrk(-PGSIZE);
}

int
main(int argc, char *argv[])
{
    printf(1, "===== ctest 시작 =====\n");
    
    test_1_tlb_hit_miss_and_invalidation();
    test_2_permission_flags();
    test_3_ipt_chaining();
    test_4_ipt_lifecycle();

    printf(1, "\n--- [테스트 결과] 성공: %d, 실패: %d ---\n", test_passed, test_failed);
    printf(1, "===== 테스트 종료 =====\n");
    exit();
}

