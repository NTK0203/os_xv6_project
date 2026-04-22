#include "param.h"
#include "types.h"
#include "defs.h"
#include "x86.h"
#include "memlayout.h"
#include "mmu.h"
#include "proc.h"
#include "elf.h"

extern char data[];  // defined by kernel.ld
pde_t *kpgdir;  // for use in scheduler()

// Set up CPU's kernel segment descriptors.
// Run once on entry on each CPU.
void
seginit(void)
{
  struct cpu *c;

  // Map "logical" addresses to virtual addresses using identity map.
  // Cannot share a CODE descriptor for both kernel and user
  // because it would have to have DPL_USR, but the CPU forbids
  // an interrupt from CPL=0 to DPL=3.
  c = &cpus[cpuid()];
  c->gdt[SEG_KCODE] = SEG(STA_X|STA_R, 0, 0xffffffff, 0);
  c->gdt[SEG_KDATA] = SEG(STA_W, 0, 0xffffffff, 0);
  c->gdt[SEG_UCODE] = SEG(STA_X|STA_R, 0, 0xffffffff, DPL_USER);
  c->gdt[SEG_UDATA] = SEG(STA_W, 0, 0xffffffff, DPL_USER);
  lgdt(c->gdt, sizeof(c->gdt));
}

// Return the address of the PTE in page table pgdir
// that corresponds to virtual address va.  If alloc!=0,
// create any required page table pages.
static pte_t *
walkpgdir(pde_t *pgdir, const void *va, int alloc)
{
  pde_t *pde;
  pte_t *pgtab;

  pde = &pgdir[PDX(va)];
  if(*pde & PTE_P){
    pgtab = (pte_t*)P2V(PTE_ADDR(*pde));
  } else {
    if(!alloc || (pgtab = (pte_t*)kalloc()) == 0)
      return 0;
    // Make sure all those PTE_P bits are zero.
    memset(pgtab, 0, PGSIZE);
    // The permissions here are overly generous, but they can
    // be further restricted by the permissions in the page table
    // entries, if necessary.
    *pde = V2P(pgtab) | PTE_P | PTE_W | PTE_U;
  }
  return &pgtab[PTX(va)];
}

// Create PTEs for virtual addresses starting at va that refer to
// physical addresses starting at pa. va and size might not
// be page-aligned.
static int
mappages(pde_t *pgdir, void *va, uint size, uint pa, int perm)
{
  char *a, *last;
  pte_t *pte;
  
  a = (char*)PGROUNDDOWN((uint)va);
  last = (char*)PGROUNDDOWN(((uint)va) + size - 1);
  for(;;){
    if((pte = walkpgdir(pgdir, a, 1)) == 0)
      return -1;
    if(*pte & PTE_P)
      panic("remap");
    *pte = pa | perm | PTE_P;
    
    if((uint) a < KERNBASE){
      //proc 유효 여부 확인 후 ipt 삽입
      struct proc *curproc = myproc(); //pid를 위한 proc 획득
      if(curproc != 0){
        uint32_t pfn = (PTE_ADDR(pa) >> PTXSHIFT); //pfn 값 계산 후 저장
        uint32_t va = (uint32_t)a; //가상주소 임시 변수
        uint16_t flags = PTE_FLAGS(*pte); //플래그 임시 변수
        ipt_insert(pfn, curproc->pid, va, flags); //ipt 삽입
      tlb_invalidate(curproc->pid, va); //tlb 무효화
      }
    }
    if(a == last)
      break;
    a += PGSIZE;
    pa += PGSIZE;
  }
  return 0;
}

// There is one page table per process, plus one that's used when
// a CPU is not running any process (kpgdir). The kernel uses the
// current process's page table during system calls and interrupts;
// page protection bits prevent user code from using the kernel's
// mappings.
//
// setupkvm() and exec() set up every page table like this:
//
//   0..KERNBASE: user memory (text+data+stack+heap), mapped to
//                phys memory allocated by the kernel
//   KERNBASE..KERNBASE+EXTMEM: mapped to 0..EXTMEM (for I/O space)
//   KERNBASE+EXTMEM..data: mapped to EXTMEM..V2P(data)
//                for the kernel's instructions and r/o data
//   data..KERNBASE+PHYSTOP: mapped to V2P(data)..PHYSTOP,
//                                  rw data + free physical memory
//   0xfe000000..0: mapped direct (devices such as ioapic)
//
// The kernel allocates physical memory for its heap and for user memory
// between V2P(end) and the end of physical memory (PHYSTOP)
// (directly addressable from end..P2V(PHYSTOP)).

// This table defines the kernel's mappings, which are present in
// every process's page table.
static struct kmap {
  void *virt;
  uint phys_start;
  uint phys_end;
  int perm;
} kmap[] = {
 { (void*)KERNBASE, 0,             EXTMEM,    PTE_W}, // I/O space
 { (void*)KERNLINK, V2P(KERNLINK), V2P(data), 0},     // kern text+rodata
 { (void*)data,     V2P(data),     PHYSTOP,   PTE_W}, // kern data+memory
 { (void*)DEVSPACE, DEVSPACE,      0,         PTE_W}, // more devices
};

// Set up kernel part of a page table.
pde_t*
setupkvm(void)
{
  pde_t *pgdir;
  struct kmap *k;

  if((pgdir = (pde_t*)kalloc()) == 0)
    return 0;
  memset(pgdir, 0, PGSIZE);
  if (P2V(PHYSTOP) > (void*)DEVSPACE)
    panic("PHYSTOP too high");
  for(k = kmap; k < &kmap[NELEM(kmap)]; k++)
    if(mappages(pgdir, k->virt, k->phys_end - k->phys_start,
                (uint)k->phys_start, k->perm) < 0) {
      freevm(pgdir, 0); //pid 인자 추가
      return 0;
    }
  return pgdir;
}

// Allocate one page table for the machine for the kernel address
// space for scheduler processes.
void
kvmalloc(void)
{
  kpgdir = setupkvm();
  switchkvm();
}

// Switch h/w page table register to the kernel-only page table,
// for when no process is running.
void
switchkvm(void)
{
  lcr3(V2P(kpgdir));   // switch to the kernel page table
}

// Switch TSS and h/w page table to correspond to process p.
void
switchuvm(struct proc *p)
{
  if(p == 0)
    panic("switchuvm: no process");
  if(p->kstack == 0)
    panic("switchuvm: no kstack");
  if(p->pgdir == 0)
    panic("switchuvm: no pgdir");

  pushcli();
  mycpu()->gdt[SEG_TSS] = SEG16(STS_T32A, &mycpu()->ts,
                                sizeof(mycpu()->ts)-1, 0);
  mycpu()->gdt[SEG_TSS].s = 0;
  mycpu()->ts.ss0 = SEG_KDATA << 3;
  mycpu()->ts.esp0 = (uint)p->kstack + KSTACKSIZE;
  // setting IOPL=0 in eflags *and* iomb beyond the tss segment limit
  // forbids I/O instructions (e.g., inb and outb) from user space
  mycpu()->ts.iomb = (ushort) 0xFFFF;
  ltr(SEG_TSS << 3);
  lcr3(V2P(p->pgdir));  // switch to process's address space
  popcli();
}

// Load the initcode into address 0 of pgdir.
// sz must be less than a page.
void
inituvm(pde_t *pgdir, char *init, uint sz)
{
  char *mem;

  if(sz >= PGSIZE)
    panic("inituvm: more than a page");
  mem = kalloc();
  memset(mem, 0, PGSIZE);
  mappages(pgdir, 0, PGSIZE, V2P(mem), PTE_W|PTE_U);
  memmove(mem, init, sz);
}

// Load a program segment into pgdir.  addr must be page-aligned
// and the pages from addr to addr+sz must already be mapped.
int
loaduvm(pde_t *pgdir, char *addr, struct inode *ip, uint offset, uint sz)
{
  uint i, pa, n;
  pte_t *pte;

  if((uint) addr % PGSIZE != 0)
    panic("loaduvm: addr must be page aligned");
  for(i = 0; i < sz; i += PGSIZE){
    if((pte = walkpgdir(pgdir, addr+i, 0)) == 0)
      panic("loaduvm: address should exist");
    pa = PTE_ADDR(*pte);
    if(sz - i < PGSIZE)
      n = sz - i;
    else
      n = PGSIZE;
    if(readi(ip, P2V(pa), offset+i, n) != n)
      return -1;
  }
  return 0;
}

// Allocate page tables and physical memory to grow process from oldsz to
// newsz, which need not be page aligned.  Returns new size or 0 on error.
int
allocuvm(pde_t *pgdir, uint oldsz, uint newsz)
{
  char *mem;
  uint a;
  struct proc *curproc = myproc(); //현재 프로세스 정보 변수 추가

  if(newsz >= KERNBASE)
    return 0;
  if(newsz < oldsz)
    return oldsz;

  a = PGROUNDUP(oldsz);
  for(; a < newsz; a += PGSIZE){
    mem = kalloc();
    if(mem == 0){
      cprintf("allocuvm out of memory\n");
      deallocuvm(pgdir, newsz, oldsz, curproc->pid); //pid 인자 추가
      return 0;
    }
    memset(mem, 0, PGSIZE);
    if(mappages(pgdir, (char*)a, PGSIZE, V2P(mem), PTE_W|PTE_U) < 0){
      cprintf("allocuvm out of memory (2)\n");
      deallocuvm(pgdir, newsz, oldsz, curproc->pid); //pid 인자 추가
      kfree(mem);
      return 0;
    }
  }
  return newsz;
}

// Deallocate user pages to bring the process size from oldsz to
// newsz.  oldsz and newsz need not be page-aligned, nor does newsz
// need to be less than oldsz.  oldsz can be larger than the actual
// process size.  Returns the new process size.
int
deallocuvm(pde_t *pgdir, uint oldsz, uint newsz, int pid) //pid 인자 추가
{
  pte_t *pte;
  uint a, pa;

  if(newsz >= oldsz)
    return oldsz;
  
  //pid 값 검사
  if(pid <= 0)
    panic("deallocuvm: invalid pid");

  a = PGROUNDUP(newsz);
  for(; a  < oldsz; a += PGSIZE){
    pte = walkpgdir(pgdir, (char*)a, 0);
    if(!pte)
      a = PGADDR(PDX(a) + 1, 0, 0) - PGSIZE;
    else if((*pte & PTE_P) != 0){
      pa = PTE_ADDR(*pte);
      if(pa == 0)
        panic("kfree");
      
      //ipt 제거 함수 호출
      uint32_t pfn= (pa >> PTXSHIFT); //pfn 계산 후 저장
      uint32_t va = PGROUNDDOWN(a); //가상주소 임시 변수
        
      int remaining_mappings = ipt_remove(pfn, pid, va);

      //남은 매핑이 0개일 때만 kfree 호출
      if(remaining_mappings == 0){
        char *v = P2V(pa);
        kfree(v);
      }
      tlb_invalidate(pid, va); //tlb 무효화
      *pte = 0;
    }
  }
  return newsz;
}

// Free a page table and all the physical memory pages
// in the user part.
void
freevm(pde_t *pgdir, int pid) //pid 인자 추가
{
  uint i;

  if(pgdir == 0)
    panic("freevm: no pgdir");
  deallocuvm(pgdir, KERNBASE, 0, pid); //pid 도 같이 추가 전달
  for(i = 0; i < NPDENTRIES; i++){
    if(pgdir[i] & PTE_P){
      char * v = P2V(PTE_ADDR(pgdir[i]));
      kfree(v);
    }
  }
  kfree((char*)pgdir);
}

// Clear PTE_U on a page. Used to create an inaccessible
// page beneath the user stack.
void
clearpteu(pde_t *pgdir, char *uva)
{
  pte_t *pte;

  pte = walkpgdir(pgdir, uva, 0);
  if(pte == 0)
    panic("clearpteu");
  *pte &= ~PTE_U;
}

// Given a parent process's page table, create a copy
// of it for a child.
pde_t*
copyuvm(pde_t *pgdir, uint sz, int pid) //자식 pid 인자 추가
{
  pde_t *d;
  pte_t *pte;
  uint pa, i, flags;
  char *mem;

  if((d = setupkvm()) == 0)
    return 0;
  for(i = 0; i < sz; i += PGSIZE){
    if((pte = walkpgdir(pgdir, (void *) i, 0)) == 0)
      panic("copyuvm: pte should exist");
    if(!(*pte & PTE_P))
      panic("copyuvm: page not present");
    pa = PTE_ADDR(*pte);
    flags = PTE_FLAGS(*pte);
    if((mem = kalloc()) == 0)
      goto bad;
    memmove(mem, (char*)P2V(pa), PGSIZE);
    
    //자식 프로세스에 대한 매핑을 직접 walkpgdir로 매핑
    pte_t *child_pte; //자식 pte 포인터 변수
    if((child_pte = walkpgdir(d, (void*)i, 1)) == 0){ //매핑
      kfree(mem);
      goto bad;
    }
    *child_pte = V2P(mem) | flags | PTE_P; //PTE 플래그 값 설정
    
    //ipt 삽입
    uint32_t pfn = (V2P(mem) >> PTXSHIFT);
    uint32_t va = (uint32_t)i;
    uint16_t ipt_flags = PTE_FLAGS(*child_pte);
    ipt_insert(pfn, pid, va, ipt_flags);
    
    tlb_invalidate(pid, va);//tlb 무효화
  }
  return d;

bad:
  freevm(d, pid); //pid 전달 추가
  return 0;
}

//PAGEBREAK!
// Map user virtual address to kernel address.
char*
uva2ka(pde_t *pgdir, char *uva)
{
  pte_t *pte;

  pte = walkpgdir(pgdir, uva, 0);
  if((*pte & PTE_P) == 0)
    return 0;
  if((*pte & PTE_U) == 0)
    return 0;
  return (char*)P2V(PTE_ADDR(*pte));
}

// Copy len bytes from p to user address va in page table pgdir.
// Most useful when pgdir is not the current page table.
// uva2ka ensures this only works for PTE_U pages.
int
copyout(pde_t *pgdir, uint va, void *p, uint len)
{
  char *buf, *pa0;
  uint n, va0;

  buf = (char*)p;
  while(len > 0){
    va0 = (uint)PGROUNDDOWN(va);
    pa0 = uva2ka(pgdir, (char*)va0);
    if(pa0 == 0)
      return -1;
    n = PGSIZE - (va - va0);
    if(n > len)
      n = len;
    memmove(pa0 + (va - va0), buf, n);
    len -= n;
    buf += n;
    va = va0 + PGSIZE;
  }
  return 0;
}

//PAGEBREAK!
// Blank page.
//PAGEBREAK!
// Blank page.
//PAGEBREAK!
// Blank page.

//소프트웨어 페이지 워커, 프로세스 최상위 디렉토리를 워킹하며 SW_TLB로 캐시를 찾고 가상 주소에 매핑된 물리주소와 PTE플래그
//를 추적하는 함수. TLB HIT: 1, TLB MISS 후 페이지 테이블 워킹 성공: 0, 실패: -1 리턴
int
sw_vtop(pde_t *pgdir, int pid, const void *va, uint32_t *pa_out, uint16_t *pte_flags_out)
{
  uint32_t pa;
  uint16_t flags;
  
  //tlb 조회를 하고 1이면 HIT하여 캐시로 즉시 조회
  if(tlb_lookup(pid, (uint)va, &pa, &flags) == 1){
    //매핑 정보 인자 값에 저장
    if(pa_out)
      *pa_out = pa;
    if(pte_flags_out)
      *pte_flags_out = flags;
    return 1; //히트
  }
  
  //미스 이후 로직
  pde_t *pde;
  pte_t *pgtab;
  pte_t *pte;
  const void *va_aligned = (const void*)PGROUNDDOWN((uint)va); //페이지 정렬후 재 저장
  
  //pgdir 유효 검사
  if(pgdir == 0)
    return -1; //실패
  
  pde = &pgdir[PDX(va_aligned)]; //pgdir 인덱스로 pde 구하기
  
  //P비트 검사 후 페이지 테이블 값 계산하여 저장
  if(*pde & PTE_P)
    pgtab = (pte_t*)P2V(PTE_ADDR(*pde));
  else
    return -1; //실패

  pte = &pgtab[PTX(va_aligned)]; //페이지 테이블로부터 pte 구하기
  if(!(*pte & PTE_P)) //pte 검증
    return -1;
  
  //물리주소, 플래그 저장
  pa = PTE_ADDR(*pte);
  flags = PTE_FLAGS(*pte);
  
  tlb_insert(pid, (uint)va, pa, flags); //페이지를 찾은 후 해당 결과를 tlb에 저장
  
  //매핑 정보 인자 값에 저장
  if(pa_out)
    *pa_out = pa;
  if(pte_flags_out)
    *pte_flags_out = flags;

  return 0; //miss, 페이지 테이블 매핑 성공
}

//IPT COW 체이닝을 확인하기 위한 커널 함수, 임의의 두 가상주소를 같은 pa로 매핑한 후 해당 pa를 리턴
int
k_test_chain(void)
{
  char *mem; //할당받을 페이지 주소 포인터 변수
  struct proc *curproc = myproc(); //현재 프로세스 proc

  //새 페이지 할당
  if((mem = kalloc()) == 0)
    return -1;
  memset(mem, 0, PGSIZE);

  uint pa = V2P(mem); //물리 주소 매핑

  //임의 가상주소 1을 pa에 매핑
  if(mappages(curproc->pgdir, (void*)0x60000000, PGSIZE, pa, PTE_W|PTE_U) < 0){
    kfree(mem);
    return -1;
  }
  //임의 가상주소2를 pa에 매핑
  if(mappages(curproc->pgdir, (void*)0x70000000, PGSIZE, pa, PTE_W|PTE_U) < 0){
    kfree(mem);
    return -1;
  }
  return pa; //pa 리턴
}

