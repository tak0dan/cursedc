struct s { struct s *n; }; int main(void){ struct s a; a.n = &a; return a.n->n == &a; }
