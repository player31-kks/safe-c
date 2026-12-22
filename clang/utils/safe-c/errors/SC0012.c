struct node { struct node *_In_pool _Nullable next; };
void link(struct node *a, struct node *b) { a->next = b; }
