// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2015 MediaTek Inc.
 */

#include <linux/bitops.h>
#include <linux/bug.h>
#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/stddef.h>
#include <linux/string.h>
#include <linux/vmalloc.h>

#include "cmdq_core.h"
#include "cmdq_sec.h"
#include "cmdq_sec_iwc_common_k44.h"
#include "cmdqsectl_api.h"

#define CMDQ_SEC_TRUSTZONE_TA_UUID	"5c071864-505d-11e4-9e35-164230d1df67"

/* the TA appends up to 4 instructions to the command */
#define CMDQ_K44_TA_RESERVED_SIZE	(4 * CMDQ_INST_SIZE)

static u64 cmdq_sec_engines_to_k44(u64 engines, u64 *dropped)
{
	const u64 common = GENMASK_ULL(CMDQ_SEC_ISP_SMXIO, 0);
	const u64 dpe_wpe = GENMASK_ULL(CMDQ_SEC_WPEO2, CMDQ_SEC_DPE);
	u64 out;

	out = engines & common;
	out |= ((engines & dpe_wpe) >> CMDQ_SEC_DPE) << CMDQ_K44_SEC_DPE;
	*dropped |= engines & ~(common | dpe_wpe);

	return out;
}

static s32 cmdq_sec_command_to_k44(const struct iwcCmdqCommand_t *src,
	struct iwc44CmdqCommand_t *dst)
{
	const struct iwcCmdqMetadata_t *meta = &src->metadata;
	u64 dropped = 0;
	u32 i;

	if (src->commandSize + CMDQ_K44_TA_RESERVED_SIZE >
		sizeof(dst->pVABase)) {
		CMDQ_ERR("[SEC][KREE]thread:%u command size %u > %zu\n",
			src->thread, src->commandSize,
			sizeof(dst->pVABase) - CMDQ_K44_TA_RESERVED_SIZE);
		return -EFAULT;
	}

	if (meta->addrListLength > CMDQ_K44_IWC_MAX_ADDR_LIST_LENGTH) {
		CMDQ_ERR("[SEC][KREE]thread:%u addr list length %u > %u\n",
			src->thread, meta->addrListLength,
			CMDQ_K44_IWC_MAX_ADDR_LIST_LENGTH);
		return -EINVAL;
	}

	dst->thread = src->thread;
	dst->scenario = src->scenario;
	dst->priority = src->priority;
	dst->commandSize = src->commandSize;
	dst->engineFlag = cmdq_sec_engines_to_k44(src->engineFlag, &dropped);
	memcpy(dst->pVABase, src->pVABase, src->commandSize);

	dst->waitCookie = src->waitCookie;
	dst->resetExecCnt = src->resetExecCnt;
	dst->callerPid = src->callerPid;
	memcpy(dst->callerName, src->callerName, sizeof(dst->callerName));

	dst->metadata.addrListLength = meta->addrListLength;
	for (i = 0; i < meta->addrListLength; i++) {
		const struct iwcCmdqAddrMetadata_t *s = &meta->addrList[i];
		struct iwc44CmdqAddrMetadata_t *d = &dst->metadata.addrList[i];

		d->instrIndex = s->instrIndex;
		d->type = s->type;
		d->baseHandle = s->baseHandle;
		d->blockOffset = s->blockOffset;
		d->offset = s->offset;
		d->size = s->size;
		d->port = s->port;
	}

	dst->metadata.enginesNeedDAPC =
		cmdq_sec_engines_to_k44(meta->enginesNeedDAPC, &dropped);
	dst->metadata.enginesNeedPortSecurity =
		cmdq_sec_engines_to_k44(meta->enginesNeedPortSecurity,
			&dropped);
	dst->metadata.secMode = meta->secMode;

	dst->hNormalTask = src->hNormalTask;

	if (dropped)
		CMDQ_ERR("[SEC][KREE]thread:%u dropped engines 0x%llx\n",
			src->thread, dropped);

	return 0;
}

static s32 cmdq_sec_msg_to_k44(const struct iwcCmdqMessage_t *msg,
	struct iwc44CmdqMessage_t *k44, u32 cmd)
{
	memset(k44, 0, sizeof(*k44));
	k44->cmd = cmd;
	k44->debug.logLevel = msg->debug.logLevel;
	k44->debug.enableProfile = msg->debug.enableProfile;

	switch (cmd) {
	case CMD_CMDQ_TL_SUBMIT_TASK:
		return cmdq_sec_command_to_k44(&msg->command, &k44->command);
	case CMD_CMDQ_TL_CANCEL_TASK:
		k44->cancelTask.thread = msg->cancelTask.thread;
		k44->cancelTask.waitCookie = msg->cancelTask.waitCookie;
		break;
	case CMD_CMDQ_TL_PATH_RES_ALLOCATE:
	case CMD_CMDQ_TL_PATH_RES_RELEASE:
		k44->pathResource.shareMemoyPA = msg->pathResource.shareMemoyPA;
		k44->pathResource.size = msg->pathResource.size;
		k44->pathResource.useNormalIRQ = msg->pathResource.useNormalIRQ;
		break;
	default:
		break;
	}

	return 0;
}

static void cmdq_sec_msg_from_k44(const struct iwc44CmdqMessage_t *k44,
	struct iwcCmdqMessage_t *msg, u32 cmd)
{
	const struct iwc44CmdqCancelTask_t *cancel = &k44->cancelTask;
	const struct iwc44CmdqSecStatus_t *status = &k44->secStatus;

	msg->rsp = k44->rsp;

	if (cmd == CMD_CMDQ_TL_CANCEL_TASK) {
		msg->cancelTask.thread = cancel->thread;
		msg->cancelTask.waitCookie = cancel->waitCookie;
		msg->cancelTask.throwAEE = cancel->throwAEE;
		msg->cancelTask.hasReset = cancel->hasReset;
		msg->cancelTask.irqStatus = cancel->irqStatus;
		msg->cancelTask.irqFlag = cancel->irqFlag;
		msg->cancelTask.errInstr[0] = cancel->errInstr[0];
		msg->cancelTask.errInstr[1] = cancel->errInstr[1];
		msg->cancelTask.regValue = cancel->regValue;
		msg->cancelTask.pc = cancel->pc;
	}

	msg->secStatus.step = status->step;
	msg->secStatus.status = status->status;
	memcpy(msg->secStatus.args, status->args, sizeof(status->args));
	memcpy(msg->secStatus.sec_inst, status->sec_inst,
		sizeof(status->sec_inst));
	msg->secStatus.inst_index = status->inst_index;
	memcpy(msg->secStatus.dispatch, status->dispatch,
		sizeof(status->dispatch));
}

void cmdq_sec_setup_tee_context(struct cmdq_sec_tee_context *tee)
{
	memset(tee, 0, sizeof(*tee));
	strscpy(tee->uuid, CMDQ_SEC_TRUSTZONE_TA_UUID, sizeof(tee->uuid));
}

s32 cmdq_sec_init_context(struct cmdq_sec_tee_context *tee)
{
	return 0;
}

s32 cmdq_sec_deinit_context(struct cmdq_sec_tee_context *tee)
{
	return 0;
}

s32 cmdq_sec_allocate_wsm(struct cmdq_sec_tee_context *tee,
	void **wsm_buffer, u32 size, void **wsm_buf_ex, u32 size_ex,
	void **wsm_buf_ex2, u32 size_ex2)
{
	if (!wsm_buffer || !wsm_buf_ex || !wsm_buf_ex2)
		return -EINVAL;

	/* KREE_RegisterSharedmem accepts linear map buffers only */
	tee->k44_msg = kzalloc(sizeof(*tee->k44_msg), GFP_KERNEL);
	tee->nwd_msg = vzalloc(size);
	tee->nwd_msg_ex = vzalloc(size_ex);
	tee->nwd_msg_ex2 = vzalloc(size_ex2);

	if (!tee->k44_msg || !tee->nwd_msg || !tee->nwd_msg_ex ||
		!tee->nwd_msg_ex2) {
		CMDQ_ERR("[SEC][KREE]allocate_wsm failed\n");
		kfree(tee->k44_msg);
		vfree(tee->nwd_msg);
		vfree(tee->nwd_msg_ex);
		vfree(tee->nwd_msg_ex2);
		tee->k44_msg = NULL;
		tee->nwd_msg = NULL;
		tee->nwd_msg_ex = NULL;
		tee->nwd_msg_ex2 = NULL;
		return -ENOMEM;
	}

	*wsm_buffer = tee->nwd_msg;
	*wsm_buf_ex = tee->nwd_msg_ex;
	*wsm_buf_ex2 = tee->nwd_msg_ex2;

	return 0;
}

s32 cmdq_sec_free_wsm(struct cmdq_sec_tee_context *tee,
	void **wsm_buffer)
{
	if (!wsm_buffer)
		return -EINVAL;

	kfree(tee->k44_msg);
	vfree(tee->nwd_msg);
	vfree(tee->nwd_msg_ex);
	vfree(tee->nwd_msg_ex2);
	tee->k44_msg = NULL;
	tee->nwd_msg = NULL;
	tee->nwd_msg_ex = NULL;
	tee->nwd_msg_ex2 = NULL;
	*wsm_buffer = NULL;

	return 0;
}

s32 cmdq_sec_open_session(struct cmdq_sec_tee_context *tee,
	void *wsm_buffer)
{
	int ret;

	if (!wsm_buffer || wsm_buffer != tee->nwd_msg || !tee->k44_msg) {
		CMDQ_ERR("[SEC][KREE]open_session: invalid wsm buffer 0x%p\n",
			wsm_buffer);
		return -EINVAL;
	}

	if (!tee->session) {
		ret = KREE_CreateSession(tee->uuid, &tee->session);
		if (ret != TZ_RESULT_SUCCESS) {
			CMDQ_ERR("[SEC][KREE]CreateSession %s failed 0x%x\n",
				tee->uuid, ret);
			tee->session = 0;
			return -EFAULT;
		}
	}

	if (!tee->mem_session) {
		ret = KREE_CreateSession(TZ_TA_MEM_UUID, &tee->mem_session);
		if (ret != TZ_RESULT_SUCCESS) {
			CMDQ_ERR("[SEC][KREE]CreateSession %s failed 0x%x\n",
				TZ_TA_MEM_UUID, ret);
			tee->mem_session = 0;
			return -EFAULT;
		}
	}

	CMDQ_MSG("[SEC][KREE]open_session: session:0x%x mem_session:0x%x\n",
		tee->session, tee->mem_session);

	return 0;
}

s32 cmdq_sec_close_session(struct cmdq_sec_tee_context *tee)
{
	int ret;

	if (tee->session) {
		ret = KREE_CloseSession(tee->session);
		if (ret != TZ_RESULT_SUCCESS)
			CMDQ_ERR("[SEC][KREE]close session failed 0x%x\n",
				ret);
		tee->session = 0;
	}

	if (tee->mem_session) {
		ret = KREE_CloseSession(tee->mem_session);
		if (ret != TZ_RESULT_SUCCESS)
			CMDQ_ERR("[SEC][KREE]close mem session failed 0x%x\n",
				ret);
		tee->mem_session = 0;
	}

	return 0;
}

s32 cmdq_sec_execute_session(struct cmdq_sec_tee_context *tee,
	u32 cmd, s32 timeout_ms, bool share_mem_ex, bool share_mem_ex2)
{
	struct iwcCmdqMessage_t *msg = tee->nwd_msg;
	struct iwc44CmdqMessage_t *k44 = tee->k44_msg;
	struct KREE_SHAREDMEM_PARAM shm_param;
	KREE_SHAREDMEM_HANDLE shm_handle = 0;
	union MTEEC_PARAM param[4];
	s32 status;
	int ret, unreg;

	if (!msg || !k44 || !tee->session || !tee->mem_session) {
		CMDQ_ERR("[SEC][KREE]cmd:%u session not ready\n", cmd);
		return -EINVAL;
	}

	/* ISP and client meta are not supported by the TA */
	if (share_mem_ex || share_mem_ex2) {
		CMDQ_ERR("[SEC][KREE]cmd:%u ex:%d ex2:%d not supported\n",
			cmd, share_mem_ex, share_mem_ex2);
		return -EINVAL;
	}

	status = cmdq_sec_msg_to_k44(msg, k44, cmd);
	if (status < 0)
		return status;

	shm_param.buffer = k44;
	shm_param.size = sizeof(*k44);
	ret = KREE_RegisterSharedmem(tee->mem_session, &shm_handle,
		&shm_param);
	if (ret != TZ_RESULT_SUCCESS) {
		CMDQ_ERR("[SEC][KREE]cmd:%u RegisterSharedmem failed 0x%x\n",
			cmd, ret);
		return -EFAULT;
	}

	memset(param, 0, sizeof(param));
	param[0].memref.handle = shm_handle;
	param[0].memref.offset = 0;
	param[0].memref.size = sizeof(*k44);
	ret = KREE_TeeServiceCall(tee->session, cmd,
		TZ_ParamTypes1(TZPT_MEMREF_INPUT), param);

	unreg = KREE_UnregisterSharedmem(tee->mem_session, shm_handle);
	if (unreg != TZ_RESULT_SUCCESS)
		CMDQ_ERR("[SEC][KREE]cmd:%u UnregisterSharedmem failed 0x%x\n",
			cmd, unreg);

	if (ret == TZ_RESULT_SUCCESS)
		cmdq_sec_msg_from_k44(k44, msg, cmd);

	if (ret != TZ_RESULT_SUCCESS || k44->rsp < 0)
		CMDQ_ERR("[SEC][KREE]cmd:%u tz:0x%x rsp:%d sec:%d step:0x%x\n",
			cmd, ret, k44->rsp, k44->secStatus.status,
			k44->secStatus.step);

	return ret == TZ_RESULT_SUCCESS ? 0 : -EFAULT;
}
