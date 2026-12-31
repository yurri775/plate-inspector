# Suivi de Plate Inspector

Objectif de portfolio. Construire une station d’inspection en C++20 qui rend une décision explicable, détecte les images qu’elle doit transmettre à un opérateur et tient sous une charge mesurée.

| Jalon | État | Critère de validation |
|---|---|---|
| V1 · Images | Livré et testé sous Kali WSL | Même résultat attendu sur 100 images annotées, lecture tronquée envoyée en revue et lot vide signalé. |
| V2 · Vidéo | Livré et testé sous Kali WSL | 100 verdicts identiques en séquentiel et multithread. Une surcharge provoque des pertes traçables. Un flux tronqué échoue sans rapport partiel. |
| V2 · Mesurer la performance | Benchmark intégré à GitHub Actions | Cinq essais par mode sur le même flux, avec médianes de débit et de latence p95 et comparaison en surcharge. Les résultats se consultent dans le dernier run Actions réussi. |
| V3 · Démo opérateur | À faire | Afficher la plaque, la raison de la décision, les images envoyées en revue et l’état de la file dans une démo courte. |
| Validation sur données externes | À faire | Sélectionner des images dont les conditions d’usage sont vérifiées et mesurer les écarts avec le lot synthétique. |

## Les décisions à connaître

- **Défaut ou incertitude.** Un trou manquant sur une zone lisible déclenche un rejet. Un reflet fort ou un contraste ambigu déclenche une revue. Une revue est une décision que l’opérateur peut traiter.
- **File pleine.** En mode bloquant, l’entrée attend qu’un worker libère une place. En mode abandon, la nouvelle image est écartée. Le CSV garde son numéro et la raison de la perte.
- **Mesures.** La latence est mesurée après la lecture d’une image, entre son arrivée dans le pipeline et la fin de l’inspection. Le débit inclut les lectures entre les images. Pour comparer deux essais, utilise le même clip et le même environnement.
- **Données.** Les plaques de démonstration sont générées avec deux graines distinctes. Les résultats décrivent la caméra fixe simulée. La validation sur une vraie ligne est un chantier distinct.

## Comment tenir le suivi

À chaque livraison, note dans le prochain commit ou dans le [journal des versions](CHANGELOG.md) la fonctionnalité, la commande de vérification, le résultat et l’étape suivante. Pour une mesure de performance, garde aussi le lien du run, les paramètres de file et de workers et le nombre d’images. Le [README](README.md) contient les commandes de démarrage et le protocole de mesure.
