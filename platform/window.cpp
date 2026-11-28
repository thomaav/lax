#include <cassert>

#include <utils/util.h>

#include "window.h"

static void default_key_callback(GLFWwindow *window, int key, int scancode, int action, int mods)
{
	UNUSED(scancode);
	UNUSED(mods);

	/* Exiting. */
	if (key == GLFW_KEY_Q && action == GLFW_PRESS)
	{
		glfwSetWindowShouldClose(window, GL_TRUE);
	}
	else if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS)
	{
		glfwSetWindowShouldClose(window, GL_TRUE);
	}
}

glfw_window::~glfw_window()
{
	glfwDestroyWindow(m_window);
	glfwTerminate();
}

void glfw_window::init()
{

	glfwInit();

	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
	glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);

	/* Borderless windowed fullscreen: a plain window covering the monitor, without exclusive fullscreen. Exclusive
	 * fullscreen changes the display mode, which is slow on startup and teardown and blanks the screen. */
	GLFWmonitor *monitor = glfwGetPrimaryMonitor();
	const GLFWvidmode *mode = glfwGetVideoMode(monitor);
	int monitor_x = 0;
	int monitor_y = 0;
	glfwGetMonitorPos(monitor, &monitor_x, &monitor_y);

	glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	m_window = glfwCreateWindow(mode->width, mode->height, "lax", nullptr, nullptr);
	glfwSetWindowPos(m_window, monitor_x, monitor_y); /* Not supported on Wayland, where the compositor decides. */
	glfwShowWindow(m_window);

	glfwSetKeyCallback(m_window, default_key_callback);
}

bool glfw_window::step()
{
	glfwPollEvents();

	if (glfwWindowShouldClose(m_window))
	{
		return false;
	}

	return true;
}

VkResult glfw_window::create_vulkan_surface(VkInstance instance, VkSurfaceKHR &surface)
{
	return glfwCreateWindowSurface(instance, m_window, nullptr, &surface);
}

void glfw_window::get_framebuffer_size(int &width, int &height)
{
	glfwGetFramebufferSize(m_window, &width, &height);
}

std::vector<const char *> glfw_window::get_required_surface_extensions()
{
	u32 extension_count = 0;
	const char **extensions = glfwGetRequiredInstanceExtensions(&extension_count);
	return { extensions, extensions + extension_count };
}
