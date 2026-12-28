#ifndef PICOLIBC_HWRPB_H
#define PICOLIBC_HWRPB_H

#include <stdint.h>

#define HWRPB_IDENT 0x4857525042000000ULL

extern const struct HWRPB * const hwrpb_ptr;

struct HWRPB {
    uint64_t q_BASE;               /* Physical address of base of HWRPB */
    uint64_t q_IDENT;              /* Identifying string 'HWRPB\0\0\0' */
    uint64_t q_REVISION;           /* HWRPB version number */
    uint64_t q_HWRPB_SIZE;         /* HWPRB size */
    uint64_t q_PRIMARY;            /* ID of primary processor */
    uint64_t q_PAGESIZE;           /* System page size in bytes */
    uint64_t q_PA_SIZE;            /* Physical address size in bits */
    uint64_t q_ASN_MAX;            /* Maximum ASN value */
    uint64_t q_SERIALNUM[2];       /* System serial number */
    uint64_t q_SYSTYPE;            /* Alpha system type (Laser) */
    uint64_t q_SYSVAR;             /* Laser system subtype */
    uint64_t q_SYSREV;             /* System revision */
    uint64_t q_ICLK_FREQ;          /* Interval clock interrupt frequency */
    uint64_t q_CC_FREQ;            /* Cycle Counter frequency */
    uint64_t q_VPTBR;              /* Virtual page table base register */
    uint64_t q_RSVD_ARCH;          /* Reserved for architecture use, SBZ */
    uint64_t q_THB_OFFSET;         /* Offset to Translation Buffer Hint Block */
    uint64_t q_NPROC;              /* Number of processor supported */
    uint64_t q_SLOT_SIZE;          /* Size of Per-CPU Slots in bytes */
    uint64_t q_SLOT_OFFSET;        /* Offset to Per-CPU Slots */
    uint64_t q_NUM_CTBS;           /* Number of CTBs in CTB table */
    uint64_t q_CTB_SIZE;           /* Size of largest CTB in CTB table */
    uint64_t q_CTB_OFFSET;         /* Offset to Console Terminal Block */
    uint64_t q_CRB_OFFSET;         /* Offset to Console Routine Block */
    uint64_t q_MEM_OFFSET;         /* Offset to Memory Data Descriptors */
    uint64_t q_CONFIG_OFFSET;      /* Offset to Configuration Data Table */
    uint64_t q_FRU_OFFSET;         /* Offset to FRU Table */
    uint64_t q_SAVE_TERM;          /* Starting VA of SAVE_TERM routine */
    uint64_t q_SAVE_TERM_VALUE;    /* Procedure Value of SAVE_TERM routine */
    uint64_t q_RESTORE_TERM;       /* Starting VA of RESTORE_TERM routine */
    uint64_t q_RESTORE_TERM_VALUE; /* Procedure Value of RESTORE_TERM routine */
    uint64_t q_RESTART;            /* VA of restart routine */
    uint64_t q_RESTART_VALUE;      /* Restart procedure value */
    uint64_t q_RSVD_SW;            /* Reserved to System Software */
    uint64_t q_RSVD_HW;            /* Reserved to Hardware */
    uint64_t q_CHKSUM;             /* Checksum of HWRPB */
    uint64_t q_RXRDY;              /* RX Ready bitmask */
    uint64_t q_TXRDY;              /* TX Ready bitmask */
    uint64_t q_DSRDB_OFFSET;       /* Offset to Dynamic System Recognition Data Block */
};

struct CRB_ENTRY {
    uint64_t q_V_ADDRESS;
    uint64_t q_P_ADDRESS;
    uint64_t q_PAGE_COUNT;
};

struct CRB {
    uint64_t         q_VDISPATCH;
    uint64_t         q_PDISPATCH;
    uint64_t         q_VFIXUP;
    uint64_t         q_PFIXUP;
    uint64_t         q_ENTRIES;
    uint64_t         q_PAGES;
    struct CRB_ENTRY r_ENTRY[2];
};

/* OpenVMS Null Frame Procedure Descriptor (kind = 8, flags = 0x18) */
struct VMS_PROC_DESC {
    uint64_t q_FLAGS_AND_KIND; /* Offset 0x00: 0x1808 */
    uint64_t q_ENTRY;          /* Offset 0x08: _dispatch_ code entry address */
};

#endif // PICOLIBC_HWRPB_H
