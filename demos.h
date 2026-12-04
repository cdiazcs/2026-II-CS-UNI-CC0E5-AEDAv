/** @brief Declaraciones de las funciones de demostración de estructuras de datos y utilidades. @file demos.h @ingroup demos */

#ifndef __DEMOS_H__
#define __DEMOS_H__
#include "types.h"
#include "containers/trees/heap.h"

/** @brief Demostración de operaciones y renderizado de `Vector`. */
void DemoVector();
/** @brief Demostración de contenedores personalizados y serialización. */
void DemoCustomContainer();
/** @brief Demostración de condición de carrera en operaciones concurrentes. */
void DemoRaceCondition();
/** @brief Demostración de listas enlazadas (simple, doble, circular) y su renderizado. */
void DemoLinkedList();
/** @brief Demostración de montículos (`Heap` / `MinHeap` / `MaxHeap`) y `rebuild()`. */
void DemoHeap();
/** @brief Demostración de árboles binarios, recorridos de Euler y `AVLTree`. */
void DemoBinaryTree();
/** @brief Demostración de tablas hash (`HashTable`) con encadenamiento. */
void DemoHashTable();
/** @brief Demostración de árboles de Merkle (`MerkleTree`) y pruebas de auditoría. */
void DemoMerkleTree();
/** @brief Demostración de posicionamiento directo en consola con `gotoxy`. */
void DemoGotoxy();

/** @brief Demostración de la API y del balanceo de `BTree`. */
void DemoBTree();
/** @brief Demostración de la API y del balanceo de `BStarTree`. */
void DemoBStarTree();
/** @brief Comparación polimórfica `BTree` vs `BStarTree` y tabla de ocupación con 10 000 claves. */
void DemoBTreeComparison();
/** @brief Demostración de inserciones concurrentes en un `BStarTree` con verificación de invariantes. */
void DemoBTreeConcurrency();
/** @brief Inserta rectángulos en un R-Tree validando tras cada paso, lo dibuja y consulta una región; true si todo es válido. */
bool DemoRTree();
/** @brief Árbol B+ de orden 4: inserta, busca, recorre un rango por las hojas y borra, validando y dibujando con BTreeLayout. */
bool DemoBPlusTree();
/** @brief Guarda un árbol B+ en output/ con el formato BPLUS, lo carga y compara orden, registros y referencias. */
bool DemoBPlusPersistence();
/** @brief Hilos escritores y lectores sobre un árbol B+; verifica claves, orden por hojas e invariantes. */
bool DemoBPlusConcurrency();
/** @brief Grafo ponderado no dirigido: imprime vértices y aristas, prueba rechazos y borrado, y verifica el validador. */
bool DemoGraph();
/** @brief Guarda un grafo en output/ con el formato GRAPH, lo carga y compara su serialización. */
bool DemoGraphPersistence();
/** @brief Inserciones concurrentes de vértices y aristas en un grafo dirigido; verifica conteos y validador. */
bool DemoGraphConcurrency();
/** @brief A* con ZeroHeuristic, EuclideanHeuristic y ManhattanHeuristic sobre la misma cuadrícula; compara ruta, coste y expansiones. */
bool DemoAStar();
/** @brief Con AEDAV_WITH_VTK guarda la escena del grafo con ruta A* en output/vtk_astar.png; sin VTK avisa y devuelve true. */
bool DemoVTKGraph();
/** @brief Con AEDAV_WITH_VTK guarda la escena del R-Tree en output/vtk_rtree.png; sin VTK avisa y devuelve true. */
bool DemoVTKRTree();

#endif // __DEMOS_H__