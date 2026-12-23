# Contrôle de santé

Les contrôles vérifient, sans rien modifier :

- le système : Git, Node.js, Python, Bubblewrap, trousseau, espace disque ;
- chaque agent : le programme démarre, ses fichiers de paramètres sont valides, sa licence est configurée, il respecte les règles ;
- chaque dépôt suivi : état, hooks, fichiers de paramètres, identifiants écrits en clair.

La colonne des conseils indique quoi faire. Le rapport s'exporte en CSV. Dans un terminal : `aamctl check`.
