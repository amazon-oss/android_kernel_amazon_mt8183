/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2015 MediaTek Inc.
 */

#ifndef __CMDQ_SEC_TRUSTZONE_H__
#define __CMDQ_SEC_TRUSTZONE_H__

#include <linux/types.h>

#include "tz_cross/trustzone.h"
#include "tz_cross/ta_mem.h"
#include "trustzone/kree/system.h"
#include "trustzone/kree/mem.h"

struct iwc44CmdqMessage_t;

struct cmdq_sec_tee_context {
	char uuid[40];
	KREE_SESSION_HANDLE session;
	KREE_SESSION_HANDLE mem_session;
	void *nwd_msg;
	void *nwd_msg_ex;
	void *nwd_msg_ex2;
	struct iwc44CmdqMessage_t *k44_msg;
};

#endif	/* __CMDQ_SEC_TRUSTZONE_H__ */
