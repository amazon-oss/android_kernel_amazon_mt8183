/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2015 MediaTek Inc.
 */

#ifndef __CMDQ_K44_SEC_IWC_COMMON_H__
#define __CMDQ_K44_SEC_IWC_COMMON_H__

/* shared DRAM
 * bit x = 1 means thread x raise IRQ
 */
#define CMDQ_K44_SEC_SHARED_IRQ_RAISED_OFFSET (0x0)
#define CMDQ_K44_SEC_SHARED_THR_CNT_OFFSET (0x100)
#define CMDQ_K44_SEC_SHARED_TASK_VA_OFFSET (0x200)
#define CMDQ_K44_SEC_SHARED_OP_OFFSET (0x300)

/* commanad buffer & metadata */
#define CMDQ_K44_TZ_CMD_BLOCK_SIZE	 (32 * 1024)

#define CMDQ_K44_IWC_MAX_CMD_LENGTH (32 * 1024 / 4)

#define CMDQ_K44_IWC_MAX_ADDR_LIST_LENGTH (30)

#define CMDQ_K44_IWC_CLIENT_NAME (16)

#define CMDQ_K44_SEC_MESSAGE_INST_LEN (8)
#define CMDQ_K44_SEC_DISPATCH_LEN (8)

enum CMDQ_K44_IWC_ADDR_METADATA_TYPE {
	CMDQ_K44_IWC_H_2_PA = 0, /* sec handle to sec PA */
	CMDQ_K44_IWC_H_2_MVA = 1, /* sec handle to sec MVA */
	CMDQ_K44_IWC_NMVA_2_MVA = 2, /* map normal MVA to secure world */
	CMDQ_K44_IWC_PH_2_MVA = 3, /* protected handle to sec MVA */
};

enum CMDQ_K44_SEC_ENG_ENUM {
	/* MDP */
	CMDQ_K44_SEC_MDP_RDMA0 = 0,
	CMDQ_K44_SEC_MDP_RDMA1,	/* 1 */
	CMDQ_K44_SEC_MDP_WDMA,	/* 2 */
	CMDQ_K44_SEC_MDP_WROT0,	/* 3 */
	CMDQ_K44_SEC_MDP_WROT1,	/* 4 */

	/* DISP */
	CMDQ_K44_SEC_DISP_RDMA0,	/* 5 */
	CMDQ_K44_SEC_DISP_RDMA1,	/* 6 */
	CMDQ_K44_SEC_DISP_WDMA0,	/* 7 */
	CMDQ_K44_SEC_DISP_WDMA1,	/* 8 */
	CMDQ_K44_SEC_DISP_OVL0,	/* 9 */
	CMDQ_K44_SEC_DISP_OVL1,	/* 10 */
	CMDQ_K44_SEC_DISP_OVL2,	/* 11 */
	CMDQ_K44_SEC_DISP_2L_OVL0,	/* 12 */
	CMDQ_K44_SEC_DISP_2L_OVL1,	/* 13 */
	CMDQ_K44_SEC_DISP_2L_OVL2,	/* 14 */

	/* ISP */
	CMDQ_K44_SEC_ISP_IMGI,	/* 15 */
	CMDQ_K44_SEC_ISP_VIPI,	/* 16 */
	CMDQ_K44_SEC_ISP_LCEI,	/* 17 */
	CMDQ_K44_SEC_ISP_IMG2O,	/* 18 */
	CMDQ_K44_SEC_ISP_IMG3O,	/* 19 */
	CMDQ_K44_SEC_ISP_SMXIO,	/* 20 */
	CMDQ_K44_SEC_DPE,		/* 21 */
	CMDQ_K44_SEC_OWE,		/* 22 */
	CMDQ_K44_SEC_WPEI,		/* 23 */
	CMDQ_K44_SEC_WPEO,		/* 24 */
	CMDQ_K44_SEC_WPEI2,		/* 25 */
	CMDQ_K44_SEC_WPEO2,		/* 26 */

	CMDQ_K44_SEC_MAX_ENG_COUNT	/* ALWAYS keep at the end */
};

/*  */
/* IWC message */
/*  */
struct iwc44CmdqAddrMetadata_t {
	/* [IN]_d, index of instruction. Update its arg_b value to real
	 * PA/MVA in secure world
	 */
	uint32_t instrIndex;

	/*
	 * Note: Buffer and offset
	 *
	 *   -------------
	 *   |     |     |
	 *   -------------
	 *   ^     ^  ^  ^
	 *   A     B  C  D
	 *
	 *	A: baseHandle
	 *	B: baseHandle + blockOffset
	 *	C: baseHandle + blockOffset + offset
	 *	A~B or B~D: size
	 */

	uint32_t type;		/* [IN] addr handle type*/
	uint64_t baseHandle;	/* [IN]_h, secure address handle */
	uint32_t blockOffset;	/* [IN]_b, block offset from handle(PA) to
				 * current block(plane)
				 */
	uint32_t offset;	/* [IN]_b, buffser offset to secure handle */
	uint32_t size;		/* buffer size */
	uint32_t port;		/* hw port id (i.e. M4U port id)*/
};
struct iwc44CmdqDebugConfig_t {
	int32_t logLevel;
	int32_t enableProfile;
};

struct iwc44CmdqSecStatus_t {
	uint32_t step;
	int32_t status;
	uint32_t args[4];
	uint32_t sec_inst[CMDQ_K44_SEC_MESSAGE_INST_LEN];
	uint32_t inst_index;
	char dispatch[CMDQ_K44_SEC_DISPATCH_LEN];
};

struct iwc44CmdqSystraceLog_t {
	uint64_t startTime;	/* start timestamp */
	uint64_t endTime;	/* end timestamp */
};

/* tablet use */
enum CMDQ_K44_IWC_DISP_MODE {
	CMDQ_K44_IWC_DISP_NON_SUPPORTED_MODE = 0,
	CMDQ_K44_IWC_DISP_SINGLE_MODE = 1,
	CMDQ_K44_IWC_DISP_VIDEO_MODE = 2,
	CMDQ_K44_IWC_MDP_USER_MODE = 3,
};

struct iwc44CmdqMetadata_t {
	uint32_t addrListLength;
	struct iwc44CmdqAddrMetadata_t
		addrList[CMDQ_K44_IWC_MAX_ADDR_LIST_LENGTH];

	uint64_t enginesNeedDAPC;
	uint64_t enginesDisableDAPC;
	uint64_t enginesNeedPortSecurity;
	uint64_t enginesDisablePortSecurity;

	enum CMDQ_K44_IWC_DISP_MODE secMode;
	/* for MDP to copy HDCP version from srcHandle to dstHandle */
	/* will remove later */
	uint32_t srcHandle;
	uint32_t dstHandle;
};

struct iwc44CmdqSectraceBuffer_t {
	uint32_t addr; /* pass VA for TCI cases, and pass PA for DCI case */
	uint32_t size;
};

struct iwc44CmdqPathResource_t {
	/* use long long for 64 bit compatible support */
	long long shareMemoyPA;
	uint32_t size;
	bool useNormalIRQ; /* use normal IRQ in SWd */
};

struct iwc44CmdqCancelTask_t {
	/* [IN] */
	int32_t thread;
	uint32_t waitCookie;

	/* [OUT] */
	bool throwAEE;
	bool hasReset;
	int32_t irqStatus; /* global secure IRQ flag */
	int32_t irqFlag; /* thread IRQ flag */
	uint32_t errInstr[2]; /* errInstr[0] = instB, errInstr[1] = instA */
	uint32_t regValue;
	uint32_t pc;
};

struct iwc44CmdqCommand_t {
	/* basic execution data */
	uint32_t thread;
	uint32_t scenario;
	uint32_t priority;
	uint32_t commandSize;
	uint64_t engineFlag;
	uint32_t pVABase[CMDQ_K44_IWC_MAX_CMD_LENGTH];

	/* exec order data */
	uint32_t waitCookie; /* [IN] index in thread's task list,
			      * it should be (nextCookie - 1)
			      */
	bool resetExecCnt;   /* [IN] reset HW thread */

	/* client info */
	int32_t callerPid;
	char callerName[CMDQ_K44_IWC_CLIENT_NAME];

	/* metadata */
	struct iwc44CmdqMetadata_t metadata;

	/* debug */
	uint64_t hNormalTask; /* handle to reference task in normal world*/
};

/* linex kernel and mobicore has their own MMU tables,
 * the latter's is used to map world shared memory and physical address
 * so mobicore dose not understand linux virtual address mapping.
 * if we want to transact a large buffer in TCI/DCI, there are 2 method
 * (both need 1 copy):
 * 1. use mc_map, to map normal world buffer to WSM, and pass secure_virt_addr
 *    in TCI/DCI buffer
 * note mc_map implies a memcopy to copy content from normal world to WSM
 * 2. declare a fixed length array in TCI/DCI struct, and its size must be < 1M
 */
struct iwc44CmdqMessage_t {
	union {
		uint32_t cmd;	/* [IN] command id */
		int32_t rsp;	/* [OUT] 0 for success, < 0 for error */
	};

	union {
		struct iwc44CmdqCommand_t command;
		struct iwc44CmdqCancelTask_t cancelTask;
		struct iwc44CmdqPathResource_t pathResource;
		struct iwc44CmdqSectraceBuffer_t sectracBuffer;
	};

	struct iwc44CmdqDebugConfig_t debug;
	struct iwc44CmdqSecStatus_t secStatus;
};

/*  */
/* ERROR code number (ERRNO) */
/* note the error result returns negative value, i.e, -(ERRNO) */
/*  */
#define	CMDQ_K44_ERR_NOMEM		(12)	/* out of memory */
#define	CMDQ_K44_ERR_FAULT		(14)	/* bad address */

#define CMDQ_K44_ERR_ADDR_CONVERT_HANDLE_2_PA (1000)
#define CMDQ_K44_ERR_ADDR_CONVERT_ALLOC_MVA   (1100)
#define CMDQ_K44_ERR_ADDR_CONVERT_ALLOC_MVA_N2S	(1101)
#define CMDQ_K44_ERR_ADDR_CONVERT_FREE_MVA	  (1200)
#define CMDQ_K44_ERR_PORT_CONFIG			  (1300)

/* param check */
#define CMDQ_K44_ERR_UNKNOWN_ADDR_METADATA_TYPE (1400)
#define CMDQ_K44_ERR_TOO_MANY_SEC_HANDLE (1401)
/* security check */
#define CMDQ_K44_ERR_SECURITY_INVALID_INSTR	  (1500)
#define CMDQ_K44_ERR_SECURITY_INVALID_SEC_HANDLE (1501)
#define CMDQ_K44_ERR_SECURITY_INVALID_DAPC_FALG (1502)
#define CMDQ_K44_ERR_INSERT_DAPC_INSTR_FAILED (1503)
#define CMDQ_K44_ERR_INSERT_PORT_SECURITY_INSTR_FAILED (1504)
#define CMDQ_K44_ERR_INVALID_SECURITY_THREAD (1505)
#define CMDQ_K44_ERR_PATH_RESOURCE_NOT_READY (1506)
#define CMDQ_K44_ERR_NULL_TASK (1507)
#define CMDQ_K44_ERR_HDCP_NOT_ALLOW_ENGINE (1508)
#define CMDQ_K44_ERR_HDCP_NOT_ALLOW_PATH (1509)
#define CMDQ_K44_ERR_HDCP_NOT_DISP_REG_PATH (1510)
#define CMDQ_K44_ERR_SECURITY_INVALID_SEC_PORT_FALG (1511)

/* msee error */
#define CMDQ_K44_ERR_OPEN_IOCTL_FAILED (1600)
/* secure access error */
#define CMDQ_K44_ERR_MAP_ADDRESS_FAILED (2001)
#define CMDQ_K44_ERR_UNMAP_ADDRESS_FAILED (2002)
#define CMDQ_K44_ERR_RESUME_WORKER_FAILED (2003)
#define CMDQ_K44_ERR_SUSPEND_WORKER_FAILED (2004)
/* HW error */
#define CMDQ_K44_ERR_SUSPEND_HW_FAILED (4001)
#define CMDQ_K44_ERR_RESET_HW_FAILED (4002)

#define CMDQ_K44_TL_ERR_UNKNOWN_IWC_CMD	   (5000)

#define CMDQ_K44_ERR_DR_IPC_EXECUTE_SESSION   (5001)
#define CMDQ_K44_ERR_DR_IPC_CLOSE_SESSION	 (5002)
#define CMDQ_K44_ERR_DR_EXEC_FAILED		   (5003)

#endif				/* __CMDQ_K44_SEC_IWC_COMMON_H__ */
