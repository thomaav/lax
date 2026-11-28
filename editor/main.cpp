#include "editor.h"

int main()
{
	editor editor = {};
	editor.build();

	while (editor.m_context.m_window.step())
	{
		editor.update();
		editor.draw();
	}
}
