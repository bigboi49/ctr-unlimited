#ifndef CTR_COLL_BSP_H
#define CTR_COLL_BSP_H

enum
{
	COLL_BSP_STACK_OFFSET = 0x70,
	COLL_BSP_SCRATCH_OFFSET = 0x108,
	COLL_BSP_PENDING_MAX = (COLL_BSP_SCRATCH_OFFSET - COLL_BSP_STACK_OFFSET) / sizeof(BspChildId),
	COLL_BSP_CHILDREN = 2,
};

// Simulate the collision stack without spatial pruning so every reachable leaf is checked.
static inline bool COLL_ValidateBsp(const struct mesh_info *mesh,
                                    bool (*validateLeaf)(const struct mesh_info *, const struct BSP *))
{
	if (mesh->bspRoot == NULL || mesh->numBspNodes <= 0)
	{
		return false;
	}
	u16 pending[COLL_BSP_PENDING_MAX];
	int count = 0;
	const struct BSP *node = mesh->bspRoot;
	// More steps than nodes means the tree loops.
	for (int steps = 0; steps < mesh->numBspNodes; steps++)
	{
		for (int i = 0; node != NULL && i < COLL_BSP_CHILDREN; i++)
		{
			const u16 child = (u16)node->data.branch.childID[i];
			if (child == BSP_CHILD_ID_NONE)
			{
				continue;
			}
			if (count == COLL_BSP_PENDING_MAX || (child & BSP_CHILD_ID_INDEX_MASK) >= mesh->numBspNodes)
			{
				return false;
			}
			pending[count++] = child;
		}
		if (count == 0)
		{
			return true;
		}
		const u16 next = pending[--count];
		node = &mesh->bspRoot[next & BSP_CHILD_ID_INDEX_MASK];
		if ((next & BSP_CHILD_ID_LEAF_FLAG) != 0)
		{
			if (!validateLeaf(mesh, node))
			{
				return false;
			}
			node = NULL;
		}
	}
	return false;
}

#endif
