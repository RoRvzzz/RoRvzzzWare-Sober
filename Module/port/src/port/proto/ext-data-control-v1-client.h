 

#ifndef EXT_DATA_CONTROL_V1_CLIENT_PROTOCOL_H
#define EXT_DATA_CONTROL_V1_CLIENT_PROTOCOL_H

#include <stdint.h>
#include <stddef.h>
#include "wayland-client.h"

#ifdef  __cplusplus
extern "C" {
#endif

struct ext_data_control_device_v1;
struct ext_data_control_manager_v1;
struct ext_data_control_offer_v1;
struct ext_data_control_source_v1;
struct wl_seat;

#ifndef EXT_DATA_CONTROL_MANAGER_V1_INTERFACE
#define EXT_DATA_CONTROL_MANAGER_V1_INTERFACE

extern const struct wl_interface ext_data_control_manager_v1_interface;
#endif
#ifndef EXT_DATA_CONTROL_DEVICE_V1_INTERFACE
#define EXT_DATA_CONTROL_DEVICE_V1_INTERFACE

extern const struct wl_interface ext_data_control_device_v1_interface;
#endif
#ifndef EXT_DATA_CONTROL_SOURCE_V1_INTERFACE
#define EXT_DATA_CONTROL_SOURCE_V1_INTERFACE

extern const struct wl_interface ext_data_control_source_v1_interface;
#endif
#ifndef EXT_DATA_CONTROL_OFFER_V1_INTERFACE
#define EXT_DATA_CONTROL_OFFER_V1_INTERFACE

extern const struct wl_interface ext_data_control_offer_v1_interface;
#endif

#define EXT_DATA_CONTROL_MANAGER_V1_CREATE_DATA_SOURCE 0
#define EXT_DATA_CONTROL_MANAGER_V1_GET_DATA_DEVICE 1
#define EXT_DATA_CONTROL_MANAGER_V1_DESTROY 2

#define EXT_DATA_CONTROL_MANAGER_V1_CREATE_DATA_SOURCE_SINCE_VERSION 1

#define EXT_DATA_CONTROL_MANAGER_V1_GET_DATA_DEVICE_SINCE_VERSION 1

#define EXT_DATA_CONTROL_MANAGER_V1_DESTROY_SINCE_VERSION 1

 
static inline void
ext_data_control_manager_v1_set_user_data(struct ext_data_control_manager_v1 *ext_data_control_manager_v1, void *user_data)
{
	wl_proxy_set_user_data((struct wl_proxy *) ext_data_control_manager_v1, user_data);
}

 
static inline void *
ext_data_control_manager_v1_get_user_data(struct ext_data_control_manager_v1 *ext_data_control_manager_v1)
{
	return wl_proxy_get_user_data((struct wl_proxy *) ext_data_control_manager_v1);
}

static inline uint32_t
ext_data_control_manager_v1_get_version(struct ext_data_control_manager_v1 *ext_data_control_manager_v1)
{
	return wl_proxy_get_version((struct wl_proxy *) ext_data_control_manager_v1);
}

static inline struct ext_data_control_source_v1 *
ext_data_control_manager_v1_create_data_source(struct ext_data_control_manager_v1 *ext_data_control_manager_v1)
{
	struct wl_proxy *id;

	id = wl_proxy_marshal_flags((struct wl_proxy *) ext_data_control_manager_v1,
			 EXT_DATA_CONTROL_MANAGER_V1_CREATE_DATA_SOURCE, &ext_data_control_source_v1_interface, wl_proxy_get_version((struct wl_proxy *) ext_data_control_manager_v1), 0, NULL);

	return (struct ext_data_control_source_v1 *) id;
}

static inline struct ext_data_control_device_v1 *
ext_data_control_manager_v1_get_data_device(struct ext_data_control_manager_v1 *ext_data_control_manager_v1, struct wl_seat *seat)
{
	struct wl_proxy *id;

	id = wl_proxy_marshal_flags((struct wl_proxy *) ext_data_control_manager_v1,
			 EXT_DATA_CONTROL_MANAGER_V1_GET_DATA_DEVICE, &ext_data_control_device_v1_interface, wl_proxy_get_version((struct wl_proxy *) ext_data_control_manager_v1), 0, NULL, seat);

	return (struct ext_data_control_device_v1 *) id;
}

static inline void
ext_data_control_manager_v1_destroy(struct ext_data_control_manager_v1 *ext_data_control_manager_v1)
{
	wl_proxy_marshal_flags((struct wl_proxy *) ext_data_control_manager_v1,
			 EXT_DATA_CONTROL_MANAGER_V1_DESTROY, NULL, wl_proxy_get_version((struct wl_proxy *) ext_data_control_manager_v1), WL_MARSHAL_FLAG_DESTROY);
}

#ifndef EXT_DATA_CONTROL_DEVICE_V1_ERROR_ENUM
#define EXT_DATA_CONTROL_DEVICE_V1_ERROR_ENUM
enum ext_data_control_device_v1_error {
	

	EXT_DATA_CONTROL_DEVICE_V1_ERROR_USED_SOURCE = 1,
};
#endif  

struct ext_data_control_device_v1_listener {
	

	void (*data_offer)(void *data,
			   struct ext_data_control_device_v1 *ext_data_control_device_v1,
			   struct ext_data_control_offer_v1 *id);
	

	void (*selection)(void *data,
			  struct ext_data_control_device_v1 *ext_data_control_device_v1,
			  struct ext_data_control_offer_v1 *id);
	

	void (*finished)(void *data,
			 struct ext_data_control_device_v1 *ext_data_control_device_v1);
	

	void (*primary_selection)(void *data,
				  struct ext_data_control_device_v1 *ext_data_control_device_v1,
				  struct ext_data_control_offer_v1 *id);
};

static inline int
ext_data_control_device_v1_add_listener(struct ext_data_control_device_v1 *ext_data_control_device_v1,
					const struct ext_data_control_device_v1_listener *listener, void *data)
{
	return wl_proxy_add_listener((struct wl_proxy *) ext_data_control_device_v1,
				     (void (**)(void)) listener, data);
}

#define EXT_DATA_CONTROL_DEVICE_V1_SET_SELECTION 0
#define EXT_DATA_CONTROL_DEVICE_V1_DESTROY 1
#define EXT_DATA_CONTROL_DEVICE_V1_SET_PRIMARY_SELECTION 2

#define EXT_DATA_CONTROL_DEVICE_V1_DATA_OFFER_SINCE_VERSION 1

#define EXT_DATA_CONTROL_DEVICE_V1_SELECTION_SINCE_VERSION 1

#define EXT_DATA_CONTROL_DEVICE_V1_FINISHED_SINCE_VERSION 1

#define EXT_DATA_CONTROL_DEVICE_V1_PRIMARY_SELECTION_SINCE_VERSION 1

#define EXT_DATA_CONTROL_DEVICE_V1_SET_SELECTION_SINCE_VERSION 1

#define EXT_DATA_CONTROL_DEVICE_V1_DESTROY_SINCE_VERSION 1

#define EXT_DATA_CONTROL_DEVICE_V1_SET_PRIMARY_SELECTION_SINCE_VERSION 1

 
static inline void
ext_data_control_device_v1_set_user_data(struct ext_data_control_device_v1 *ext_data_control_device_v1, void *user_data)
{
	wl_proxy_set_user_data((struct wl_proxy *) ext_data_control_device_v1, user_data);
}

 
static inline void *
ext_data_control_device_v1_get_user_data(struct ext_data_control_device_v1 *ext_data_control_device_v1)
{
	return wl_proxy_get_user_data((struct wl_proxy *) ext_data_control_device_v1);
}

static inline uint32_t
ext_data_control_device_v1_get_version(struct ext_data_control_device_v1 *ext_data_control_device_v1)
{
	return wl_proxy_get_version((struct wl_proxy *) ext_data_control_device_v1);
}

static inline void
ext_data_control_device_v1_set_selection(struct ext_data_control_device_v1 *ext_data_control_device_v1, struct ext_data_control_source_v1 *source)
{
	wl_proxy_marshal_flags((struct wl_proxy *) ext_data_control_device_v1,
			 EXT_DATA_CONTROL_DEVICE_V1_SET_SELECTION, NULL, wl_proxy_get_version((struct wl_proxy *) ext_data_control_device_v1), 0, source);
}

static inline void
ext_data_control_device_v1_destroy(struct ext_data_control_device_v1 *ext_data_control_device_v1)
{
	wl_proxy_marshal_flags((struct wl_proxy *) ext_data_control_device_v1,
			 EXT_DATA_CONTROL_DEVICE_V1_DESTROY, NULL, wl_proxy_get_version((struct wl_proxy *) ext_data_control_device_v1), WL_MARSHAL_FLAG_DESTROY);
}

static inline void
ext_data_control_device_v1_set_primary_selection(struct ext_data_control_device_v1 *ext_data_control_device_v1, struct ext_data_control_source_v1 *source)
{
	wl_proxy_marshal_flags((struct wl_proxy *) ext_data_control_device_v1,
			 EXT_DATA_CONTROL_DEVICE_V1_SET_PRIMARY_SELECTION, NULL, wl_proxy_get_version((struct wl_proxy *) ext_data_control_device_v1), 0, source);
}

#ifndef EXT_DATA_CONTROL_SOURCE_V1_ERROR_ENUM
#define EXT_DATA_CONTROL_SOURCE_V1_ERROR_ENUM
enum ext_data_control_source_v1_error {
	

	EXT_DATA_CONTROL_SOURCE_V1_ERROR_INVALID_OFFER = 1,
};
#endif  

struct ext_data_control_source_v1_listener {
	

	void (*send)(void *data,
		     struct ext_data_control_source_v1 *ext_data_control_source_v1,
		     const char *mime_type,
		     int32_t fd);
	

	void (*cancelled)(void *data,
			  struct ext_data_control_source_v1 *ext_data_control_source_v1);
};

static inline int
ext_data_control_source_v1_add_listener(struct ext_data_control_source_v1 *ext_data_control_source_v1,
					const struct ext_data_control_source_v1_listener *listener, void *data)
{
	return wl_proxy_add_listener((struct wl_proxy *) ext_data_control_source_v1,
				     (void (**)(void)) listener, data);
}

#define EXT_DATA_CONTROL_SOURCE_V1_OFFER 0
#define EXT_DATA_CONTROL_SOURCE_V1_DESTROY 1

#define EXT_DATA_CONTROL_SOURCE_V1_SEND_SINCE_VERSION 1

#define EXT_DATA_CONTROL_SOURCE_V1_CANCELLED_SINCE_VERSION 1

#define EXT_DATA_CONTROL_SOURCE_V1_OFFER_SINCE_VERSION 1

#define EXT_DATA_CONTROL_SOURCE_V1_DESTROY_SINCE_VERSION 1

 
static inline void
ext_data_control_source_v1_set_user_data(struct ext_data_control_source_v1 *ext_data_control_source_v1, void *user_data)
{
	wl_proxy_set_user_data((struct wl_proxy *) ext_data_control_source_v1, user_data);
}

 
static inline void *
ext_data_control_source_v1_get_user_data(struct ext_data_control_source_v1 *ext_data_control_source_v1)
{
	return wl_proxy_get_user_data((struct wl_proxy *) ext_data_control_source_v1);
}

static inline uint32_t
ext_data_control_source_v1_get_version(struct ext_data_control_source_v1 *ext_data_control_source_v1)
{
	return wl_proxy_get_version((struct wl_proxy *) ext_data_control_source_v1);
}

static inline void
ext_data_control_source_v1_offer(struct ext_data_control_source_v1 *ext_data_control_source_v1, const char *mime_type)
{
	wl_proxy_marshal_flags((struct wl_proxy *) ext_data_control_source_v1,
			 EXT_DATA_CONTROL_SOURCE_V1_OFFER, NULL, wl_proxy_get_version((struct wl_proxy *) ext_data_control_source_v1), 0, mime_type);
}

static inline void
ext_data_control_source_v1_destroy(struct ext_data_control_source_v1 *ext_data_control_source_v1)
{
	wl_proxy_marshal_flags((struct wl_proxy *) ext_data_control_source_v1,
			 EXT_DATA_CONTROL_SOURCE_V1_DESTROY, NULL, wl_proxy_get_version((struct wl_proxy *) ext_data_control_source_v1), WL_MARSHAL_FLAG_DESTROY);
}

struct ext_data_control_offer_v1_listener {
	

	void (*offer)(void *data,
		      struct ext_data_control_offer_v1 *ext_data_control_offer_v1,
		      const char *mime_type);
};

static inline int
ext_data_control_offer_v1_add_listener(struct ext_data_control_offer_v1 *ext_data_control_offer_v1,
				       const struct ext_data_control_offer_v1_listener *listener, void *data)
{
	return wl_proxy_add_listener((struct wl_proxy *) ext_data_control_offer_v1,
				     (void (**)(void)) listener, data);
}

#define EXT_DATA_CONTROL_OFFER_V1_RECEIVE 0
#define EXT_DATA_CONTROL_OFFER_V1_DESTROY 1

#define EXT_DATA_CONTROL_OFFER_V1_OFFER_SINCE_VERSION 1

#define EXT_DATA_CONTROL_OFFER_V1_RECEIVE_SINCE_VERSION 1

#define EXT_DATA_CONTROL_OFFER_V1_DESTROY_SINCE_VERSION 1

 
static inline void
ext_data_control_offer_v1_set_user_data(struct ext_data_control_offer_v1 *ext_data_control_offer_v1, void *user_data)
{
	wl_proxy_set_user_data((struct wl_proxy *) ext_data_control_offer_v1, user_data);
}

 
static inline void *
ext_data_control_offer_v1_get_user_data(struct ext_data_control_offer_v1 *ext_data_control_offer_v1)
{
	return wl_proxy_get_user_data((struct wl_proxy *) ext_data_control_offer_v1);
}

static inline uint32_t
ext_data_control_offer_v1_get_version(struct ext_data_control_offer_v1 *ext_data_control_offer_v1)
{
	return wl_proxy_get_version((struct wl_proxy *) ext_data_control_offer_v1);
}

static inline void
ext_data_control_offer_v1_receive(struct ext_data_control_offer_v1 *ext_data_control_offer_v1, const char *mime_type, int32_t fd)
{
	wl_proxy_marshal_flags((struct wl_proxy *) ext_data_control_offer_v1,
			 EXT_DATA_CONTROL_OFFER_V1_RECEIVE, NULL, wl_proxy_get_version((struct wl_proxy *) ext_data_control_offer_v1), 0, mime_type, fd);
}

static inline void
ext_data_control_offer_v1_destroy(struct ext_data_control_offer_v1 *ext_data_control_offer_v1)
{
	wl_proxy_marshal_flags((struct wl_proxy *) ext_data_control_offer_v1,
			 EXT_DATA_CONTROL_OFFER_V1_DESTROY, NULL, wl_proxy_get_version((struct wl_proxy *) ext_data_control_offer_v1), WL_MARSHAL_FLAG_DESTROY);
}

#ifdef  __cplusplus
}
#endif

#endif
