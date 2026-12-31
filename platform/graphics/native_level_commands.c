#include "native_level_pages.h"

// Positions and normalized RGB share the same 16-byte point record.
CTR_STATIC_ASSERT(sizeof(struct NativeLevelPoint) == 16);
enum { COMMAND_UNIT = MODEL_TRANSFORM_UNIT + 1, POINT_UNIT, COLOR_UNIT };
static GLuint commandArray;
struct NativeCommandStream
{
	GLuint buffers[2], textures[3];
	size_t points;
};
static struct NativeCommandStream commandStreams[2];
static unsigned commandStreamIndex;
static bool commandBound;

static void NativeCommands_Bind(struct NativeCommandStream *stream, int unit, GLenum format, GLuint buffer)
{
	glActiveTexture(GL_TEXTURE0 + unit);
	glBindTexture(GL_TEXTURE_BUFFER, stream->textures[unit - COMMAND_UNIT]);
	glTexBuffer(GL_TEXTURE_BUFFER, format, buffer);
}

static GLint commandTexels;
static const struct NativeLevelTriangle *pagedCommands;
static size_t pagedCount, pageFirst, pageEnd;

static void NativeCommands_Send(const struct NativeLevelTriangle *commands, size_t count,
                                const struct NativeLevelPoint *points, size_t pointCount, size_t capacity)
{
	const u64 start = NativePerf_DetailStart();
	struct NativeCommandStream *stream = &commandStreams[commandStreamIndex];
	commandStreamIndex = (commandStreamIndex + 1) % len(commandStreams);
	if (!stream->buffers[0])
	{
		glGenBuffers(len(stream->buffers), stream->buffers);
		glGenTextures(len(stream->textures), stream->textures);
		glBindBuffer(GL_COPY_WRITE_BUFFER, stream->buffers[0]);
		glBufferData(GL_COPY_WRITE_BUFFER, NativeCommands_Capacity(commandTexels) * sizeof(*commands), NULL, GL_STREAM_DRAW);
		// Two 24-byte commands span three RGBA32UI texels. Each reads two adjacent texels.
		NativeCommands_Bind(stream, COMMAND_UNIT, GL_RGBA32UI, stream->buffers[0]);
	}
	glBindBuffer(GL_COPY_WRITE_BUFFER, stream->buffers[0]);
	glBufferSubData(GL_COPY_WRITE_BUFFER, 0, count * sizeof(*commands), commands);
	if (pointCount)
	{
		glBindBuffer(GL_COPY_WRITE_BUFFER, stream->buffers[1]);
		if (pointCount > stream->points)
		{
			const size_t limit = NativePoints_Capacity(commandTexels);
			stream->points = capacity < limit ? capacity : limit;
			glBufferData(GL_COPY_WRITE_BUFFER, stream->points * sizeof(struct NativeLevelPoint), NULL, GL_STREAM_DRAW);
			NativeCommands_Bind(stream, POINT_UNIT, GL_RGBA32F, stream->buffers[1]);
			NativeCommands_Bind(stream, COLOR_UNIT, GL_RGBA8, stream->buffers[1]);
		}
		glBufferSubData(GL_COPY_WRITE_BUFFER, 0, pointCount * sizeof(struct NativeLevelPoint),
		                points);
	}
	for (int i = 0; i < (pointCount ? 3 : 1); i++)
	{
		glActiveTexture(GL_TEXTURE0 + COMMAND_UNIT + i);
		glBindTexture(GL_TEXTURE_BUFFER, stream->textures[i]);
	}
	glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
	glActiveTexture(GL_TEXTURE0);
	NativePerf_DetailEnd(NATIVE_DETAIL_GL_VERTICES, start);
}

static void NativeCommands_Upload(const struct NativeLevelTriangle *commands, int count)
{
	pagedCommands = NULL;
	if (!count) { return; }
	if (!commandArray)
	{
		glGenVertexArrays(1, &commandArray);
		glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &commandTexels);
	}
	if ((size_t)count > NativeCommands_Capacity(commandTexels) ||
	    nativeLevelFaces.pointCount > NativePoints_Capacity(commandTexels))
	{
		// Defer paging until the draw so multiple transparency passes
		// retain their order and use the same original command indices.
		pagedCommands = commands;
		pagedCount = count;
		pageFirst = pageEnd = 0;
		return;
	}
	NativeCommands_Send(commands, count, nativeLevelFaces.points, nativeLevelFaces.pointCount,
	                    nativeLevelFaces.pointCapacity);
}

static void NativeCommands_DrawPages(size_t start, size_t triangles)
{
	static struct NativeLevelPage page;
	size_t first = start / 3;
	while (triangles)
	{
		// Adjacent splits can share a page without merging draw state.
		if (first < pageFirst || first >= pageEnd)
		{
			const size_t count = NativeCommands_Page(&page, pagedCommands + first, pagedCount - first,
			                                        nativeLevelFaces.points, commandTexels);
			if (!count)
			{
				NATIVE_RENDERER_ERROR("%s\n", "level texture buffer cannot fit one triangle");
				return;
			}
			NativeCommands_Send(page.commands, count, page.points, page.pointsUsed, len(page.points));
			pageFirst = first;
			pageEnd = first + count;
		}
		const size_t draw = SDL_min(triangles, pageEnd - first);
		glDrawArrays(GL_TRIANGLES, (GLint)(MAX_VERTEX_BUFFER_SIZE + (first - pageFirst) * 3), (GLsizei)(draw * 3));
		first += draw;
		triangles -= draw;
	}
}

static void NativeCommands_Shutdown(void)
{
	if (commandArray)
	{
		glDeleteVertexArrays(1, &commandArray);
		for (int i = 0; i < (int)len(commandStreams); i++)
		{
			struct NativeCommandStream *stream = &commandStreams[i];
			glDeleteBuffers(len(stream->buffers), stream->buffers);
			glDeleteTextures(len(stream->textures), stream->textures);
			*stream = (struct NativeCommandStream){0};
		}
		commandArray = 0;
		pagedCommands = NULL;
		commandBound = false;
	}
}
