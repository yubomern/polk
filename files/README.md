# 💼 Caisse & Gestion de Stock — Application C++ Avancée

Application Win32 professionnelle de gestion de caisse et de stock,
développée en C++17 avec SQLite3, threads, et GDI+.

---

## 🚀 Fonctionnalités

### 📦 Gestion du Stock
- Ajouter / Modifier / Supprimer des produits
- Champs : Nom, Catégorie, Prix, Quantité
- **Upload d'image** produit avec aperçu en temps réel (GDI+)
- Barre de recherche dynamique (filtre instantané)
- Mise à jour automatique des stocks lors des ventes

### 🛒 Caisse (Point de Vente)
- Sélection de produits depuis un ComboBox
- Ajout au panier avec quantité
- Gestion du panier (ajout/suppression de lignes)
- Champ client et remise
- Calcul automatique du total net
- Validation de vente avec **déduction automatique du stock**

### 📊 Historique des Ventes
- Liste de toutes les ventes avec date, client, total
- **Génération de ticket texte (.txt)** ouvert dans Notepad
- Vue détail d'une vente
- Régénération de ticket pour une vente passée

### ⚙️ Architecture Technique
- **Thread Pool** (4 workers) — toutes les opérations DB sont asynchrones
- **Mutex** sur la base SQLite3 (thread-safe)
- **Condition Variables** via `std::condition_variable` dans le pool
- **Vectors** de `Produit`, `LigneVente`, `Vente`
- **GDI+** pour l'affichage des images produit
- **SQLite3 WAL mode** pour les écritures concurrentes
- **PostMessage** pour la synchronisation thread ↔ UI

---

## 🔨 Compilation

### Prérequis
- Visual Studio 2022 (MSVC) **ou** MinGW-w64 + CMake
- CMake ≥ 3.16
- Connexion internet (pour télécharger SQLite3 automatiquement)

### Étapes

```bash
# 1. Créer le répertoire de build
mkdir build && cd build

# 2. Configurer (MSVC)
cmake .. -G "Visual Studio 17 2022"

# ou MinGW
cmake .. -G "MinGW Makefiles"

# 3. Compiler
cmake --build . --config Release

# 4. Lancer
./Release/CaisseStockApp.exe   # MSVC
./CaisseStockApp.exe           # MinGW
```

---

## 📁 Fichiers générés
| Fichier | Description |
|---|---|
| `caisse_stock.db` | Base SQLite (créée automatiquement) |
| `ticket_N_YYYY-MM-DD.txt` | Ticket de caisse de la vente N |

---

## 🗄️ Schéma Base de Données

```sql
produits (id, nom, categorie, prix, quantite, image)
ventes   (id, date_heure, client, total, remise, net_paye)
vente_lignes (id, vente_id, produit_id, produit_nom, quantite, prix_unit, sous_total)
```

---

## 📋 Exemple de Ticket Généré

```
========================================
          TICKET DE CAISSE              
========================================
Date    : 2025-03-15 14:32:17
Client  : Mohamed Ali
N° Vente: 12
----------------------------------------
Produit              Qté      P.U.     Total
----------------------------------------
Café Arabica           2      8.50     17.00
Sucre 1kg              3      2.20      6.60
Eau Minérale           6      0.80      4.80
========================================
                   TOTAL    :     28.40 DT
                   REMISE   :      2.00 DT
                   NET PAYÉ :     26.40 DT
========================================
     Merci de votre visite !            
========================================
```
