// Finds values in a JSON text without taking memory. All of these take 0 for "not there" and pass it on.
#pragma once
#include <stdbool.h>
const char *json_space(const char *p);                      // after any blanks
const char *json_member(const char *object, const char *key);
const char *json_element(const char *array, int i);
bool json_number(const char *p, float *v);
bool json_string(const char *p, char *out, int size);       // false if it is empty or none
