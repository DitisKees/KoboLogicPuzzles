namespace KoboLogicPuzzles.Server.ImportedGrids;

/// <summary>Small-board exact finite-domain solver. No candidate is accepted on timeout.</summary>
internal sealed class LogicGrid(PuzzleGame game, int width, int height, int[] clues)
{
    internal static readonly PuzzleGame[] Games = [PuzzleGame.Masyu, PuzzleGame.Tapa, PuzzleGame.Yajilin, PuzzleGame.Heyawake, PuzzleGame.Fillomino];
    internal const int MaxDimension = 12;
    internal const string Alphabet = ".123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    internal static readonly int[] Tiles = [0, 3, 5, 6, 9, 10, 12];
    private int N => width * height;
    private bool Loop => game is PuzzleGame.Masyu or PuzzleGame.Yajilin;
    private bool Clued(int i) => game == PuzzleGame.Yajilin && clues[i] >= 0;
    private int At(int x, int y) => x >= 0 && x < width && y >= 0 && y < height ? y * width + x : -1;
    private int Next(int i, int d) => d switch { 0 => At(i % width, i / width - 1), 1 => At(i % width + 1, i / width), 2 => At(i % width, i / width + 1), _ => At(i % width - 1, i / width) };
    private IEnumerable<int> Adj(int i) => Enumerable.Range(0, 4).Select(d => Next(i,d)).Where(j => j >= 0);
    private int Room(int i) => clues[i] / 1000;
    private int CountClue(int i) => clues[i] % 1000 - 1;
    private int[] Ray(int i) { var list = new List<int>(); for (int j = Next(i, clues[i] / 100); j >= 0; j = Next(j, clues[i] / 100)) if (!Clued(j)) list.Add(j); return list.ToArray(); }
    private int[] Ring(int i) => new (int x,int y)[] {(-1,-1),(0,-1),(1,-1),(1,0),(1,1),(0,1),(-1,1),(-1,0)}
        .Select(p => At(i % width + p.x, i / width + p.y)).ToArray();
    internal static int Runs(int[] values)
    {
        if (values.All(x => x == 1)) return 8;
        var runs = new List<int>(); int count = 0, start = Array.IndexOf(values, 0);
        for (int k = 1; k <= 8; k++) { if (values[(start + k) % 8] == 1) count++; else if (count > 0) { runs.Add(count); count = 0; } }
        return runs.OrderDescending().Aggregate(0, (a,b) => 10*a+b);
    }
    internal bool ValidClues()
    {
        if (width < 2 || height < 2 || width > MaxDimension || height > MaxDimension || clues.Length != N) return false;
        if (game == PuzzleGame.Masyu) return clues.All(x => x is >= 0 and <= 2) && clues.Any(x => x > 0);
        if (game == PuzzleGame.Tapa) return clues.All(x => x == -1 || x >= 0 && x <= 1111 && Enumerable.Range(0,256).Any(m => Runs(Enumerable.Range(0,8).Select(b => (m >> b)&1).ToArray()) == x)) && clues.Contains(-1);
        if (game == PuzzleGame.Yajilin) return clues.All(x => x == -1 || x >= 0 && x / 100 < 4 && x % 100 <= MaxDimension) && clues.Contains(-1);
        if (game == PuzzleGame.Fillomino) return N < Alphabet.Length && clues.All(x => x >= 0 && x <= N);
        if (game != PuzzleGame.Heyawake || clues.Any(x => x < 0 || x >= N * 1000)) return false;
        foreach (var g in Enumerable.Range(0,N).GroupBy(Room))
        {
            var cells = g.ToArray(); int area = (cells.Max(i=>i%width)-cells.Min(i=>i%width)+1)*(cells.Max(i=>i/width)-cells.Min(i=>i/width)+1);
            if (area != cells.Length || cells.Select(CountClue).Distinct().Count()!=1 || CountClue(cells[0])>area) return false;
        }
        return true;
    }
    private int Value(char c) => Loop ? c == '#' ? 16 : c == 'x' || c == '.' ? 0 : c is >= '1' and <= '9' ? c-'0' : c is >= 'a' and <= 'f' ? c-'a'+10 : -1
        : game == PuzzleGame.Fillomino ? Alphabet.IndexOf(c) : c == '#' ? 1 : c is '.' or 'x' ? 0 : -1;
    private string Encode(int[] values) => new(values.Select((v,i) => Loop ? v == 16 ? '#' : v == 0 ? '.' : "0123456789abcdef"[v]
        : game == PuzzleGame.Fillomino ? Alphabet[v] : game==PuzzleGame.Tapa && clues[i]>=0 ? '.' : v == 1 ? '#' : 'x').ToArray());
    internal bool ValidMarks(string marks, bool complete)
    {
        if (marks.Length != N) return false;
        var a = marks.Select(Value).ToArray();
        for (int i=0;i<N;i++)
        {
            if (a[i]<0 || Loop && (a[i]>16 || a[i]==16 && game!=PuzzleGame.Yajilin)
                || Clued(i) && marks[i]!='.' || game==PuzzleGame.Tapa && clues[i]>=0 && marks[i]!='.'
                || game==PuzzleGame.Fillomino && (a[i]>N || clues[i]>0 && a[i]!=clues[i] && a[i]!=0)) return false;
            if (complete && game==PuzzleGame.Fillomino && a[i]==0) return false;
        }
        return !complete || Complete(a);
    }
    private bool Complete(int[] a)
    {
        bool Connected(Func<int,bool> selected, Func<int,IEnumerable<int>> neighbors)
        {
            var cells=Enumerable.Range(0,N).Where(selected).ToHashSet(); if(cells.Count==0) return false;
            var q=new Queue<int>(); int first=cells.First(); cells.Remove(first); q.Enqueue(first);
            while(q.TryDequeue(out int i)) foreach(int j in neighbors(i)) if(cells.Remove(j)) q.Enqueue(j);
            return cells.Count==0;
        }
        if (Loop)
        {
            for(int i=0;i<N;i++)
            {
                int v=a[i]; if (v!=16 && !Tiles.Contains(v)) return false;
                if(game==PuzzleGame.Masyu && clues[i]>0)
                {
                    if(v==0) return false;
                    bool straight=v is 5 or 10;
                    if(straight!=(clues[i]==1)) return false;
                    var adjacent=Enumerable.Range(0,4).Where(d=>(v&(1<<d))!=0).Select(d=>Next(i,d)).ToArray();
                    if(adjacent.Any(j=>j<0)) return false;
                    if(straight ? adjacent.All(j=>a[j] is 5 or 10) : adjacent.Any(j=>a[j] is not (5 or 10))) return false;
                }
                if(game==PuzzleGame.Yajilin)
                {
                    if(Clued(i)) { if(v!=0 || Ray(i).Count(j=>a[j]==16)!=clues[i]%100) return false; }
                    else if(v==0 || v==16 && Adj(i).Any(j=>a[j]==16)) return false;
                }
                for(int d=0;d<4;d++) { int j=Next(i,d); if(((v>>d)&1)!=(j<0?0:(a[j]>>((d+2)%4))&1)) return false; }
            }
            return Connected(i=>a[i] is >0 and <16, i=>Enumerable.Range(0,4).Where(d=>(a[i]&(1<<d))!=0).Select(d=>Next(i,d)));
        }
        if(game==PuzzleGame.Fillomino)
        {
            var seen=new HashSet<int>();
            for(int i=0;i<N;i++)
            {
                if(a[i]<1 || clues[i]>0 && clues[i]!=a[i]) return false;
                if(!seen.Add(i)) continue;
                var q=new Queue<int>(); q.Enqueue(i); int n=1;
                while(q.TryDequeue(out int j)) foreach(int k in Adj(j)) if(a[k]==a[i] && seen.Add(k)) { n++; q.Enqueue(k); }
                if(n!=a[i]) return false;
            }
            return true;
        }
        if(game==PuzzleGame.Tapa)
        {
            for(int i=0;i<N;i++)
            {
                if(clues[i]>=0 && (a[i]!=0 || Runs(Ring(i).Select(j=>j<0?0:a[j]).ToArray())!=clues[i])) return false;
                if(i%width<width-1 && i/width<height-1 && a[i]+a[i+1]+a[i+width]+a[i+width+1]==4) return false;
            }
            return Connected(i=>a[i]==1, Adj);
        }
        for(int i=0;i<N;i++)
        {
            if(a[i]==1 && Adj(i).Any(j=>a[j]==1)) return false;
            foreach(int d in new[]{1,2}) { int rooms=1, prev=i; for(int j=Next(i,d); a[i]==0 && j>=0 && a[j]==0; j=Next(j,d)) { if(Room(j)!=Room(prev) && ++rooms>=3) return false; prev=j; } }
        }
        return Enumerable.Range(0,N).GroupBy(Room).All(g=>CountClue(g.First())<0 || g.Sum(i=>a[i])==CountClue(g.First())) && Connected(i=>a[i]==0, Adj);
    }
    private sealed record Constraint(int[] Cells, int[][] Rows);
    internal GridProof Prove(ProofBudget budget)
    {
        if(!ValidClues()) throw new InvalidDataException("Invalid logic grid clues.");
        // A Fillomino region can be clue-free, so use the full representable integer domain,
        // including values above any given. Reject unsupported dimensions rather than truncate it.
        if(game==PuzzleGame.Fillomino && N>=Alphabet.Length) throw new InvalidDataException("Fillomino supports at most 61 cells.");
        var domains=Enumerable.Range(0,N).Select(i=>game==PuzzleGame.Fillomino ? clues[i]>0 ? new[]{clues[i]} : Enumerable.Range(1,N).ToArray()
            : Loop ? Clued(i) ? new[]{0} : game==PuzzleGame.Yajilin ? Tiles.Skip(1).Append(16).ToArray() : Tiles.Where(v=>clues[i]==0 || clues[i]==1 && v is 5 or 10 || clues[i]==2 && v is 3 or 6 or 9 or 12).ToArray()
            : game==PuzzleGame.Tapa && clues[i]>=0 ? new[]{0} : new[]{0,1}).ToArray();
        if(Loop) for(int i=0;i<N;i++) { int allowed=0; for(int d=0;d<4;d++) if(Next(i,d)>=0) allowed|=1<<d; domains[i]=domains[i].Where(v=>(v&15&~allowed)==0).ToArray(); }
        var constraints=new List<Constraint>();
        void Add(int[] cells, Func<int[],bool> predicate)
        {
            var rows=new List<int[]>(); var vals=new int[cells.Length];
            void Build(int k) { budget.Check(); if(k==cells.Length) { if(predicate(vals)) rows.Add((int[])vals.Clone()); return; } foreach(int v in domains[cells[k]]) { vals[k]=v; Build(k+1); } }
            Build(0); constraints.Add(new(cells,rows.ToArray()));
        }
        var counts=new List<(int[] Cells,int Target,int Selected)>();
        for(int i=0;i<N;i++)
        {
            budget.Check(); int cell=i;
            foreach(int d in new[]{1,2})
            {
                int j=Next(i,d); if(j<0) continue;
                if(Loop) Add([i,j],v=>((v[0]>>d)&1)==((v[1]>>((d+2)%4))&1) && !(v[0]==16 && v[1]==16));
                else if(game==PuzzleGame.Heyawake) Add([i,j],v=>v[0]+v[1]<2);
            }
            if(game==PuzzleGame.Masyu && clues[i]>0)
            {
                var neighbors=Enumerable.Range(0,4).Select(d=>Next(i,d)).ToArray();
                var dirs=Enumerable.Range(0,4).Where(d=>neighbors[d]>=0).ToArray();
                Add([i,..dirs.Select(d=>neighbors[d])], v=> {
                    var active=dirs.Select((d,k)=>(d,k)).Where(p=>(v[0]&(1<<p.d))!=0).Select(p=>v[p.k+1]).ToArray();
                    return clues[cell]==1 ? active.Any(x=>x is not (5 or 10)) : active.All(x=>x is 5 or 10);
                });
            }
            if(Clued(i)) counts.Add((Ray(i),clues[i]%100,16));
            if(game==PuzzleGame.Tapa)
            {
                if(clues[i]>=0) { var ring=Ring(i); var cells=ring.Where(j=>j>=0).ToArray(); Add(cells,v=>{int k=0;return Runs(ring.Select(j=>j<0?0:v[k++]).ToArray())==clues[cell];}); }
                if(i%width<width-1 && i/width<height-1) Add([i,i+1,i+width,i+width+1],v=>v.Sum()<4);
            }
            if(game==PuzzleGame.Heyawake)
                foreach(int d in new[]{1,2})
                {
                    var run=new List<int>{i}; int rooms=1,prev=i;
                    for(int j=Next(i,d);j>=0;j=Next(j,d)) { run.Add(j); if(Room(j)!=Room(prev) && ++rooms==3) { counts.Add((run.ToArray(),-1,1)); break; } prev=j; }
                }
        }
        if(game==PuzzleGame.Heyawake) foreach(var g in Enumerable.Range(0,N).GroupBy(Room)) if(CountClue(g.First())>=0) counts.Add((g.ToArray(),CountClue(g.First()),1));
        int count=0; string? answer=null; bool branched=false;
        void Search(int[][] ds)
        {
            budget.Check(); if(count>=2 || ds.Any(x=>x.Length==0)) return;
            bool changed;
            do
            {
                changed=false;
                foreach(var c in constraints)
                {
                    var rows=c.Rows.Where(r=>Enumerable.Range(0,r.Length).All(k=>ds[c.Cells[k]].Contains(r[k]))).ToArray();
                    if(rows.Length==0) return;
                    for(int k=0;k<c.Cells.Length;k++) { var allowed=rows.Select(r=>r[k]).Distinct().ToHashSet(); int j=c.Cells[k]; var next=ds[j].Where(allowed.Contains).ToArray(); if(next.Length<ds[j].Length) { ds[j]=next; changed=true; } }
                }
                foreach(var c in counts)
                {
                    int min=c.Cells.Count(j=>ds[j].Length==1 && ds[j][0]==c.Selected), max=c.Cells.Count(j=>ds[j].Contains(c.Selected));
                    int target=c.Target<0?1:c.Target;
                    if(max<target || c.Target>=0 && min>target) return;
                    if(max==target || c.Target>=0 && min==target)
                        foreach(int j in c.Cells.Where(j=>ds[j].Length>1 && ds[j].Contains(c.Selected))) { ds[j]=max==target?[c.Selected]:ds[j].Where(v=>v!=c.Selected).ToArray();changed=true; }
                }
                if (Loop)
                {
                    var forced = Enumerable.Range(0,N).Where(i => ds[i].All(v => v is >0 and <16)).ToArray();
                    if (forced.Length > 0)
                    {
                        // A single loop must connect all forced vertices through still-possible reciprocal edges.
                        var possible = new HashSet<int>{forced[0]};
                        var queue = new Queue<int>(); queue.Enqueue(forced[0]);
                        while (queue.TryDequeue(out int i))
                            for (int d=0;d<4;d++)
                            {
                                int j=Next(i,d);
                                if(j>=0 && ds[i].Any(v=>(v&(1<<d))!=0) && ds[j].Any(v=>(v&(1<<((d+2)%4)))!=0) && possible.Add(j))
                                    queue.Enqueue(j);
                            }
                        if(forced.Any(i=>!possible.Contains(i))) return;
                    }
                }
                if (game is PuzzleGame.Tapa or PuzzleGame.Heyawake)
                {
                    int selected=game==PuzzleGame.Tapa?1:0;
                    var forced=Enumerable.Range(0,N).Where(i=>ds[i].Length==1 && ds[i][0]==selected).ToArray();
                    if(forced.Length>0)
                    {
                        var possible=Reach(forced[0],j=>ds[j].Contains(selected));
                        if(forced.Any(i=>!possible.Contains(i)))return;
                    }
                }
                if(game==PuzzleGame.Fillomino)
                {
                    // For each fixed component, bound its size and its reachable same-value region.
                    for(int i=0;i<N;i++) if(ds[i].Length==1)
                    {
                        int value=ds[i][0]; var fixedSet=Reach(i,j=>ds[j].Length==1 && ds[j][0]==value);
                        var possible=Reach(i,j=>ds[j].Contains(value));
                        if(fixedSet.Count>value || possible.Count<value) return;
                        if(fixedSet.Count==value) foreach(int j in fixedSet.SelectMany(Adj).Distinct().Where(j=>!fixedSet.Contains(j)&&ds[j].Contains(value))) { ds[j]=ds[j].Where(v=>v!=value).ToArray(); if(ds[j].Length==0)return; changed=true; }
                        if(possible.Count==value) foreach(int j in possible.Where(j=>ds[j].Length>1)) { ds[j]=[value]; changed=true; }
                    }
                    // Every value must have a potentially large enough connected component.
                    for(int i=0;i<N;i++) if(ds[i].Length>1) { var next=ds[i].Where(v=>Reach(i,j=>ds[j].Contains(v)).Count>=v).ToArray(); if(next.Length==0)return; if(next.Length<ds[i].Length){ds[i]=next;changed=true;} }
                }
                budget.Check();
            }while(changed);
            int branch=Enumerable.Range(0,N).Where(i=>ds[i].Length>1).OrderBy(i=>ds[i].Length).FirstOrDefault(-1);
            if(branch<0) { var values=ds.Select(x=>x[0]).ToArray(); if(Complete(values)){count++;answer??=Encode(values);} return; }
            branched=true;
            foreach(int v in ds[branch]) { var copy=(int[][])ds.Clone(); copy[branch]=[v];Search(copy);if(count>=2)return; }
        }
        HashSet<int> Reach(int start,Func<int,bool> allowed) { var seen=new HashSet<int>{start};var q=new Queue<int>();q.Enqueue(start);while(q.TryDequeue(out int i))foreach(int j in Adj(i))if(allowed(j)&&seen.Add(j))q.Enqueue(j);return seen; }
        Search(domains);
        return new(count, answer, branched);
    }
}
