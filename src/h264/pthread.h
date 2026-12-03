#pragma once
/* types only: the decoder runs on one thread and src/h264/threads.cpp replaces WelsThreadLib (no real pthread call) */
typedef unsigned long pthread_t;
typedef struct { long _x[16]; } pthread_mutex_t;
typedef struct { long _x[16]; } pthread_cond_t;
typedef struct { long _x[16]; } pthread_attr_t;
typedef struct { long _x[4]; } pthread_mutexattr_t;
typedef struct { long _x[4]; } pthread_condattr_t;
