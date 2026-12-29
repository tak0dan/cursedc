int main(void){ char s[8]; sprintf(s, "%d-%s", 5, "x"); snprintf(s, 8, "%5.2f|%lu|%lld|%zu|%%", 1.5, 2ul, 3ll, (size_t)4); return strlen(s); }
